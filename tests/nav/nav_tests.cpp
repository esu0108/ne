// ナビゲーション(ne::nav): NavMesh を作る、道を探す、レイキャスト、エリアのコスト、タイルの差し替え、.nnav、シーンからの入力

#include "ne/asset/asset_database.h"
#include "support/wait.h"
#include "ne/job/job.h"
#include "ne/nav/components.h"
#include "ne/nav/crowd.h"
#include "ne/nav/nav_builder.h"
#include "ne/nav/nav_query.h"
#include "ne/nav/nav_world.h"
#include "ne/nav/scene_input.h"
#include "ne/physics/components.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/components.h"
#include "support/test_assets.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <functional>
#include <cstring>
#include <cmath>

using namespace ne;

namespace
{
    constexpr nav::area_id mud = 3;

    void add_plane( nav::build_input& input, float half )
    {
        const u32 base = static_cast<u32>( input.vertices.size() );
        input.vertices.insert( input.vertices.end(), { { -half, 0.0f, -half }, { half, 0.0f, -half }, { half, 0.0f, half }, { -half, 0.0f, half } } );
        // 上から見て反時計回り(上向き)
        input.indices.insert( input.indices.end(), { base, base + 2, base + 1, base, base + 3, base + 2 } );
    }

    // 箱の壁(scene_input と同じ組み立てを使わず、上面だけでなく側面も足す)
    void add_wall( nav::build_input& input, const glm::vec3& center, const glm::vec3& half )
    {
        const u32 base = static_cast<u32>( input.vertices.size() );
        for( u32 i = 0; i < 8; ++i )
        {
            input.vertices.push_back( center + glm::vec3( ( i & 1 ) ? half.x : -half.x, ( i & 2 ) ? half.y : -half.y, ( i & 4 ) ? half.z : -half.z ) );
        }
        const u32 faces[ 6 ][ 4 ] = { { 2, 6, 7, 3 }, { 0, 1, 5, 4 }, { 1, 3, 7, 5 }, { 0, 4, 6, 2 }, { 4, 5, 7, 6 }, { 0, 2, 3, 1 } };
        for( const auto& f : faces )
        {
            input.indices.insert( input.indices.end(), { base + f[ 0 ], base + f[ 1 ], base + f[ 2 ], base + f[ 0 ], base + f[ 2 ], base + f[ 3 ] } );
        }
    }

    float path_length( const nav::nav_path& path )
    {
        float length = 0.0f;
        for( std::size_t i = 1; i < path.points.size(); ++i )
        {
            length += glm::distance( path.points[ i - 1 ], path.points[ i ] );
        }
        return length;
    }

    float max_abs_z( const nav::nav_path& path )
    {
        float z = 0.0f;
        for( const glm::vec3& p : path.points )
        {
            z = std::max( z, std::abs( p.z ) );
        }
        return z;
    }

    // 平面の真ん中に、Z に長い壁(x = 0、|z| < 6)
    nav::build_input wall_scene()
    {
        nav::build_input input;
        add_plane( input, 10.0f );
        add_wall( input, { 0.0f, 1.0f, 0.0f }, { 0.5f, 1.0f, 6.0f } );
        return input;
    }

    nav::build_settings small_tiles()
    {
        nav::build_settings settings;
        settings.tile_size = 32;   // 6.4 m。いくつかのタイルにまたがる
        return settings;
    }
}

TEST_CASE( "壁を回り込む道を見つける" )
{
    nav::build_stats stats;
    auto mesh = nav::build_nav_mesh( wall_scene(), {}, small_tiles(), nullptr, &stats );
    REQUIRE( mesh );
    CHECK( stats.tiles > 1 );
    CHECK( stats.polygons == mesh->polygon_count() );

    nav::nav_query query( *mesh );
    const nav::nav_path path = query.find_path( { -5.0f, 0.0f, 0.0f }, { 5.0f, 0.0f, 0.0f } );
    REQUIRE( path.found() );
    CHECK( path.complete );
    CHECK( max_abs_z( path ) > 6.0f );
    CHECK( path_length( path ) > 14.0f );
    CHECK( glm::distance( path.points.front(), glm::vec3( -5.0f, 0.0f, 0.0f ) ) < 0.3f );
    CHECK( glm::distance( path.points.back(), glm::vec3( 5.0f, 0.0f, 0.0f ) ) < 0.3f );
}

TEST_CASE( "光線が当たる NavMesh の上の点" )
{
    auto mesh = nav::build_nav_mesh( wall_scene(), {}, small_tiles() );
    REQUIRE( mesh );
    const auto hit = mesh->intersect( { 3.0f, 10.0f, 4.0f }, { 0.0f, -1.0f, 0.0f } );
    REQUIRE( hit );
    CHECK( std::abs( hit->x - 3.0f ) < 1e-4f );
    CHECK( std::abs( hit->z - 4.0f ) < 1e-4f );
    CHECK( std::abs( hit->y ) < 0.3f );
    const auto slanted = mesh->intersect( { -8.0f, 5.0f, 2.0f }, glm::normalize( glm::vec3( 1.0f, -1.0f, 0.0f ) ) );
    REQUIRE( slanted );
    CHECK( std::abs( slanted->x + 3.0f ) < 0.4f );
    CHECK_FALSE( mesh->intersect( { 3.0f, 10.0f, 4.0f }, { 0.0f, 1.0f, 0.0f } ) );     // 上へ
    CHECK_FALSE( mesh->intersect( { 30.0f, 10.0f, 4.0f }, { 0.0f, -1.0f, 0.0f } ) );   // 外
    CHECK_FALSE( mesh->intersect( { 3.0f, 10.0f, 4.0f }, { 0.0f, -1.0f, 0.0f }, 5.0f ) );   // 届かない
}

TEST_CASE( "ジョブで並列に作っても同じ NavMesh になる" )
{
    auto jobs = job::scheduler::create( { .worker_threads = 2 } ).value();
    auto serial = nav::build_nav_mesh( wall_scene(), {}, small_tiles() );
    auto parallel = nav::build_nav_mesh( wall_scene(), {}, small_tiles(), jobs.get() );
    REQUIRE( serial );
    REQUIRE( parallel );
    CHECK( serial->tiles() == parallel->tiles() );
    CHECK( serial->polygon_count() == parallel->polygon_count() );
    CHECK( serial->write() == parallel->write() );
}

TEST_CASE( "レイキャストは壁に当たり、開けた所では当たらない" )
{
    auto mesh = nav::build_nav_mesh( wall_scene(), {}, small_tiles() );
    REQUIRE( mesh );
    nav::nav_query query( *mesh );

    const auto blocked = query.raycast( { -5.0f, 0.0f, 0.0f }, { 5.0f, 0.0f, 0.0f } );
    REQUIRE( blocked );
    CHECK( blocked->hit );
    CHECK( std::abs( blocked->position.x + 0.9f ) < 0.25f );
    CHECK( blocked->normal.x < -0.9f );
    CHECK( blocked->fraction < 0.5f );

    const auto open = query.raycast( { -5.0f, 0.0f, 8.0f }, { 5.0f, 0.0f, 8.0f } );
    REQUIRE( open );
    CHECK_FALSE( open->hit );
    CHECK( open->fraction == 1.0f );

    CHECK_FALSE( query.raycast( { 0.0f, 0.0f, 50.0f }, { 1.0f, 0.0f, 50.0f } ) );   // 始点が NavMesh に無い
}

TEST_CASE( "近い点は NavMesh の上に寄せ、遠すぎれば無い" )
{
    auto mesh = nav::build_nav_mesh( wall_scene(), {}, small_tiles() );
    REQUIRE( mesh );
    nav::nav_query query( *mesh );

    const auto p = query.nearest_point( { 3.0f, 1.5f, 3.0f } );
    REQUIRE( p );
    CHECK( std::abs( p->x - 3.0f ) < 0.01f );
    CHECK( std::abs( p->z - 3.0f ) < 0.01f );
    CHECK( std::abs( p->y ) < 0.3f );

    CHECK_FALSE( query.nearest_point( { 3.0f, 20.0f, 3.0f } ) );
    CHECK_FALSE( query.nearest_point( { 30.0f, 0.0f, 0.0f } ) );
}

TEST_CASE( "エリアのコストで避け、外したエリアは通らない" )
{
    nav::build_input input;
    add_plane( input, 20.0f );
    input.volumes.push_back( { .world = glm::mat4( 1.0f ), .half_extents = { 2.0f, 1.0f, 8.0f }, .area = mud } );
    auto mesh = nav::build_nav_mesh( input, {}, small_tiles() );
    REQUIRE( mesh );
    nav::nav_query query( *mesh );
    const glm::vec3 from( -8.0f, 0.0f, 0.0f );
    const glm::vec3 to( 8.0f, 0.0f, 0.0f );

    bool has_mud = false;
    mesh->for_each_polygon( [ & ]( std::span<const glm::vec3>, nav::area_id area ) { has_mud = has_mud || area == mud; } );
    CHECK( has_mud );

    const nav::nav_path straight = query.find_path( from, to );
    REQUIRE( straight.complete );
    CHECK( max_abs_z( straight ) < 0.5f );

    nav::query_filter costly;
    costly.set_cost( mud, 20.0f );
    const nav::nav_path around = query.find_path( from, to, costly );
    REQUIRE( around.complete );
    CHECK( max_abs_z( around ) > 7.5f );

    nav::query_filter closed;
    closed.exclude( mud );
    const nav::nav_path avoid = query.find_path( from, to, closed );
    REQUIRE( avoid.complete );
    CHECK( max_abs_z( avoid ) > 7.5f );
    const auto outside_mud = query.nearest_point( { 0.0f, 0.0f, 0.0f }, closed );   // 泥の外の一番近い所(端は x = ±2)
    REQUIRE( outside_mud );
    CHECK( std::abs( outside_mud->x ) > 1.8f );

    CHECK( costly.cost( mud ) == 20.0f );
    costly.set_cost( mud, 0.5f );
    CHECK( costly.cost( mud ) == 1.0f );
}

TEST_CASE( "通れなくする箱の中は NavMesh に無い" )
{
    nav::build_input input;
    add_plane( input, 10.0f );
    input.volumes.push_back( { .world = glm::mat4( 1.0f ), .half_extents = { 3.0f, 1.0f, 3.0f } } );
    auto mesh = nav::build_nav_mesh( input, {}, small_tiles() );
    REQUIRE( mesh );
    nav::nav_query query( *mesh, { .search_extent = { 1.0f, 2.0f, 1.0f } } );
    CHECK_FALSE( query.nearest_point( { 0.0f, 0.0f, 0.0f } ) );
    CHECK( query.nearest_point( { 6.0f, 0.0f, 0.0f } ) );
}

TEST_CASE( "狭い隙間は太いエージェントを通さない" )
{
    nav::build_input input;
    add_plane( input, 20.0f );
    // x = 0 の壁。z = 0 に幅 1.2 m の隙間
    add_wall( input, { 0.0f, 1.0f, -10.6f }, { 0.5f, 1.0f, 10.0f } );
    add_wall( input, { 0.0f, 1.0f, 10.6f }, { 0.5f, 1.0f, 10.0f } );
    const glm::vec3 from( -5.0f, 0.0f, 0.0f );
    const glm::vec3 to( 5.0f, 0.0f, 0.0f );

    nav::agent_type thin;
    thin.radius = 0.3f;
    auto thin_mesh = nav::build_nav_mesh( input, thin, small_tiles() );
    REQUIRE( thin_mesh );
    CHECK( nav::nav_query( *thin_mesh ).find_path( from, to ).complete );

    nav::agent_type wide;
    wide.radius = 0.8f;
    auto wide_mesh = nav::build_nav_mesh( input, wide, small_tiles() );
    REQUIRE( wide_mesh );
    const nav::nav_path blocked = nav::nav_query( *wide_mesh ).find_path( from, to );
    REQUIRE( blocked.found() );
    CHECK_FALSE( blocked.complete );
    CHECK( blocked.points.back().x < 0.0f );
}

TEST_CASE( "タイルを外して作り直す" )
{
    const nav::build_input input = wall_scene();
    auto mesh = nav::build_nav_mesh( input, {}, small_tiles() );
    REQUIRE( mesh );
    const std::vector<nav::tile_coord> tiles = mesh->tiles();
    REQUIRE( tiles.size() > 1 );
    CHECK( std::is_sorted( tiles.begin(), tiles.end() ) );
    const u32 polygons = mesh->polygon_count();

    const nav::tile_coord at = mesh->tile_of( { 0.0f, 0.0f, 0.0f } );
    REQUIRE( mesh->has_tile( at ) );
    mesh->baked()->remove( at );
    CHECK_FALSE( mesh->has_tile( at ) );
    CHECK( mesh->polygon_count() < polygons );
    CHECK_FALSE( nav::nav_query( *mesh, { .search_extent = { 0.5f, 2.0f, 0.5f } } ).nearest_point( { 1.5f, 0.0f, 1.5f } ) );   // タイルの中ほど

    auto data = nav::build_tile( input, *mesh, at );
    REQUIRE( data );
    REQUIRE_FALSE( data->empty() );
    REQUIRE( mesh->baked()->add( at, *data ) );
    CHECK( mesh->has_tile( at ) );
    CHECK( mesh->polygon_count() == polygons );
    CHECK( nav::nav_query( *mesh ).find_path( { -5.0f, 0.0f, 0.0f }, { 5.0f, 0.0f, 0.0f } ).complete );

    // 壊れたデータは受け取らない
    std::vector<u8> broken = *data;
    broken[ 0 ] ^= 0xff;
    CHECK_FALSE( mesh->baked()->add( at, broken ) );
    CHECK( mesh->has_tile( at ) );

    // 範囲の外のタイルは空
    auto outside = nav::build_tile( input, *mesh, { 100, 100 } );
    REQUIRE( outside );
    CHECK( outside->empty() );
}

TEST_CASE( ".nnav に書いて読むと同じ NavMesh になり、壊れたファイルは読まない" )
{
    nav::agent_type agent;
    agent.name = "小さい人";
    agent.radius = 0.3f;
    auto mesh = nav::build_nav_mesh( wall_scene(), agent, small_tiles() );
    REQUIRE( mesh );
    const std::vector<std::byte> file = mesh->write();

    auto loaded = nav::nav_mesh::read( file );
    REQUIRE( loaded );
    CHECK( loaded->tiles() == mesh->tiles() );
    CHECK( loaded->polygon_count() == mesh->polygon_count() );
    CHECK( loaded->agent().name == "小さい人" );
    CHECK( loaded->agent().radius == 0.3f );
    CHECK( loaded->settings().tile_size == 32 );
    CHECK( loaded->origin() == mesh->origin() );
    CHECK( loaded->write() == file );

    const nav::nav_path a = nav::nav_query( *mesh ).find_path( { -5.0f, 0.0f, 0.0f }, { 5.0f, 0.0f, 0.0f } );
    const nav::nav_path b = nav::nav_query( *loaded ).find_path( { -5.0f, 0.0f, 0.0f }, { 5.0f, 0.0f, 0.0f } );
    CHECK( a.points == b.points );

    auto nav_asset = nav::nav_mesh::load( file, guid{ 0, 7 } );
    REQUIRE( nav_asset );
    CHECK( nav_asset->id() == guid{ 0, 7 } );

    CHECK_FALSE( nav::nav_mesh::read( std::span( file ).first( file.size() / 2 ) ) );
    std::vector<std::byte> wrong = file;
    wrong[ 0 ] = std::byte{ 0 };
    CHECK_FALSE( nav::nav_mesh::read( wrong ) );
    CHECK_FALSE( nav::nav_mesh::read( {} ) );
}

TEST_CASE( "三角形が無い、作り方がおかしい、入力が壊れているなら作れない" )
{
    CHECK_FALSE( nav::build_nav_mesh( {}, {}, {} ) );
    nav::build_settings zero;
    zero.cell_size = 0.0f;
    CHECK_FALSE( nav::build_nav_mesh( wall_scene(), {}, zero ) );
    nav::build_input broken = wall_scene();
    broken.indices.back() = 1000;
    CHECK_FALSE( nav::build_nav_mesh( broken, {}, {} ) );
    nav::build_input odd = wall_scene();
    odd.areas.assign( 2, nav::ground );
    CHECK_FALSE( nav::build_nav_mesh( odd, {}, {} ) );
}

namespace
{
    constexpr guid floor_mesh{ 0, 300 };
    constexpr guid missing_mesh{ 0, 301 };
}

TEST_CASE( "シーンの静的なコライダーと modifier を集める" )
{
    test::asset_folder folder;
    folder.add_floor_mesh( floor_mesh, 5.0f );
    folder.finish();
    auto assets = asset::asset_database::load( folder.path() );
    REQUIRE( assets );

    entt::registry registry;
    const auto add = [ & ]( const glm::vec3& position, physics::shape shape ) {
        const entt::entity e = registry.create();
        registry.emplace<scene::transform>( e, scene::transform{ .position = position } );
        registry.emplace<physics::collider>( e, physics::collider{ .shape = shape } );
        return e;
    };
    const entt::entity box = add( { 10.0f, 0.0f, 0.0f }, physics::box_shape{ glm::vec3( 1.0f, 2.0f, 3.0f ) } );
    registry.get<scene::transform>( box ).scale = glm::vec3( 2.0f );
    add( { 0.0f, 0.0f, 0.0f }, physics::mesh_shape{ floor_mesh } );
    add( { 0.0f, 0.0f, 0.0f }, physics::mesh_shape{ missing_mesh } );
    registry.emplace<physics::rigid_body>( add( { 0.0f, 5.0f, 0.0f }, physics::sphere_shape{} ) );   // 動く物は入れない
    const entt::entity sensor = add( { 0.0f, 5.0f, 0.0f }, physics::sphere_shape{} );
    registry.get<physics::collider>( sensor ).sensor = true;                                        // センサーも入れない
    registry.emplace<physics::collider>( registry.create() );                                       // transform が無い

    const entt::entity modifier = registry.create();
    registry.emplace<scene::transform>( modifier, scene::transform{ .position = glm::vec3( 1.0f, 0.0f, 2.0f ) } );
    registry.emplace<nav::nav_modifier>( modifier, nav::nav_modifier{ .half_extents = glm::vec3( 1.5f ), .area = mud } );

    std::vector<std::string> warnings;
    const nav::build_input input = nav::collect_build_input( registry, &*assets, &warnings );
    REQUIRE( warnings.size() == 1 );
    CHECK( warnings[ 0 ].find( missing_mesh.to_string() ) != std::string::npos );

    // 箱 12 枚と床の三角形
    REQUIRE( input.indices.size() % 3 == 0 );
    CHECK( input.indices.size() / 3 > 12 );
    CHECK( std::all_of( input.indices.begin(), input.indices.end(), [ & ]( u32 i ) { return i < input.vertices.size(); } ) );
    glm::vec3 lo( 1e9f ), hi( -1e9f );
    for( const glm::vec3& v : input.vertices )
    {
        lo = glm::min( lo, v );
        hi = glm::max( hi, v );
    }
    CHECK( hi.x == doctest::Approx( 12.0f ) );   // 箱: 中心 10、半分 1 × 拡大 2
    CHECK( hi.y == doctest::Approx( 4.0f ) );
    CHECK( lo.z == doctest::Approx( -6.0f ) );
    CHECK( lo.x == doctest::Approx( -5.0f ) );   // 床

    REQUIRE( input.volumes.size() == 1 );
    CHECK( input.volumes[ 0 ].area == mud );
    CHECK( input.volumes[ 0 ].half_extents == glm::vec3( 1.5f ) );
    CHECK( glm::vec3( input.volumes[ 0 ].world[ 3 ] ) == glm::vec3( 1.0f, 0.0f, 2.0f ) );

    // 集めたもので焼ける(床の上を歩ける)
    auto mesh = nav::build_nav_mesh( input, {}, {} );
    REQUIRE( mesh );
    CHECK( nav::nav_query( *mesh ).nearest_point( { -3.0f, 0.0f, -3.0f } ) );
}

TEST_CASE( "鏡コピーの拡大のメッシュコライダーも上の面を歩ける" )
{
    test::asset_folder folder;
    folder.add_floor_mesh( floor_mesh, 5.0f );
    folder.finish();
    auto assets = asset::asset_database::load( folder.path() );
    REQUIRE( assets );

    entt::registry registry;
    const entt::entity floor = registry.create();
    registry.emplace<scene::transform>( floor, scene::transform{ .scale = glm::vec3( -1.0f, 1.0f, 1.0f ) } );
    registry.emplace<physics::collider>( floor, physics::collider{ .shape = physics::mesh_shape{ floor_mesh } } );

    const nav::build_input input = nav::collect_build_input( registry, &*assets, nullptr );
    auto mesh = nav::build_nav_mesh( input, {}, {} );
    REQUIRE( mesh );
    CHECK( nav::nav_query( *mesh ).nearest_point( { -3.0f, 0.0f, -3.0f } ) );
}

TEST_CASE( "球とカプセルは閉じた形になる" )
{
    entt::registry registry;
    const entt::entity ball = registry.create();
    registry.emplace<scene::transform>( ball, scene::transform{ .position = glm::vec3( 0.0f, 3.0f, 0.0f ) } );
    registry.emplace<physics::collider>( ball, physics::collider{ .shape = physics::sphere_shape{ 1.0f } } );
    const entt::entity pill = registry.create();
    registry.emplace<scene::transform>( pill, scene::transform{ .position = glm::vec3( 5.0f, 0.0f, 0.0f ) } );
    registry.emplace<physics::collider>( pill, physics::collider{ .shape = physics::capsule_shape{ .half_height = 1.0f, .radius = 0.5f } } );

    const nav::build_input input = nav::collect_build_input( registry );
    glm::vec3 lo( 1e9f ), hi( -1e9f );
    for( const glm::vec3& v : input.vertices )
    {
        lo = glm::min( lo, v );
        hi = glm::max( hi, v );
    }
    CHECK( hi.y == doctest::Approx( 4.0f ) );   // 球の上
    CHECK( lo.y == doctest::Approx( -1.5f ) );  // カプセルの下(中心 0、円柱 1 + 半径 0.5)
    CHECK( hi.x == doctest::Approx( 5.5f ) );
}

// --- 群衆 ---

namespace
{
    entt::entity add_agent( entt::registry& registry, const glm::vec3& position, float speed = 3.5f )
    {
        const entt::entity e = registry.create();
        registry.emplace<scene::transform>( e, scene::transform{ .position = position } );
        registry.emplace<nav::nav_agent>( e, nav::nav_agent{ .speed = speed } );
        return e;
    }

    // 1/30 秒ずつ seconds 秒進める。each は毎回の後に
    void run_crowd( nav::crowd& crowd, entt::registry& registry, const nav::nav_mesh& mesh, float seconds, const std::function<void()>& each = {},
                    job::scheduler* jobs = nullptr )
    {
        for( int i = 0; i < static_cast<int>( seconds * 30.0f ); ++i )
        {
            crowd.update( registry, &mesh, 1.0f / 30.0f, jobs );
            if( each )
            {
                each();
            }
        }
    }

    glm::vec3 position_of( const entt::registry& registry, entt::entity e ) { return registry.get<scene::transform>( e ).position; }
}

TEST_CASE( "crowd: 壁を回り込んで目的地に着き、進む向きを向く。NavMesh の上から出ない" )
{
    auto mesh = nav::build_nav_mesh( wall_scene(), {}, small_tiles() );
    REQUIRE( mesh );
    entt::registry registry;
    const entt::entity e = add_agent( registry, { -5.0f, 0.0f, 0.0f } );
    nav::crowd crowd;
    crowd.update( registry, &*mesh, 1.0f / 30.0f );
    CHECK( nav::status_of( registry, e ) == nav::agent_status::idle );

    nav::set_destination( registry, e, { 5.0f, 0.0f, 0.0f } );
    CHECK( nav::status_of( registry, e ) == nav::agent_status::waiting );
    float max_z = 0.0f;
    run_crowd( crowd, registry, *mesh, 12.0f, [ & ] {
        const glm::vec3 p = position_of( registry, e );
        max_z = std::max( max_z, std::abs( p.z ) );
        if( std::abs( p.z ) < 6.0f )   // 壁(|x| < 0.5、|z| < 6)の中に入らない
        {
            CHECK( std::abs( p.x ) > 0.5f );
        }
    } );
    CHECK( nav::status_of( registry, e ) == nav::agent_status::arrived );
    CHECK( glm::distance( position_of( registry, e ), glm::vec3( 5.0f, 0.0f, 0.0f ) ) < 0.3f );
    CHECK( max_z > 6.0f );
    CHECK( crowd.statistics().agents == 1 );

    // 止める
    nav::set_destination( registry, e, { -5.0f, 0.0f, 8.0f } );
    run_crowd( crowd, registry, *mesh, 0.5f );
    CHECK( nav::status_of( registry, e ) == nav::agent_status::moving );
    nav::stop( registry, e );
    const glm::vec3 stopped = position_of( registry, e );
    run_crowd( crowd, registry, *mesh, 2.0f );
    CHECK( nav::status_of( registry, e ) == nav::agent_status::idle );
    CHECK( glm::distance( position_of( registry, e ), stopped ) < 1.5f );   // 減速の分だけ進む
}

TEST_CASE( "crowd: 向かい合って行き違う 2 体はお互いの半径より近づかず、どちらも着く" )
{
    nav::build_input input;
    add_plane( input, 10.0f );
    auto mesh = nav::build_nav_mesh( input, {}, small_tiles() );
    REQUIRE( mesh );
    entt::registry registry;
    const entt::entity a = add_agent( registry, { -5.0f, 0.0f, 0.0f } );
    const entt::entity b = add_agent( registry, { 5.0f, 0.0f, 0.02f } );
    nav::set_destination( registry, a, { 5.0f, 0.0f, 0.0f } );
    nav::set_destination( registry, b, { -5.0f, 0.0f, 0.0f } );
    nav::crowd crowd;
    float closest = 100.0f;
    run_crowd( crowd, registry, *mesh, 10.0f, [ & ] { closest = std::min( closest, glm::distance( position_of( registry, a ), position_of( registry, b ) ) ); } );
    const float radius = mesh->agent().radius;
    CHECK( closest > radius * 2.0f * 0.9f );
    CHECK( nav::status_of( registry, a ) == nav::agent_status::arrived );
    CHECK( nav::status_of( registry, b ) == nav::agent_status::arrived );
    CHECK( glm::distance( position_of( registry, a ), glm::vec3( 5.0f, 0.0f, 0.0f ) ) < 0.4f );
}

TEST_CASE( "crowd: 届かない目的地では一番近い所で止まって unreachable。焼き直した NavMesh では探し直す" )
{
    nav::build_input input;
    add_plane( input, 10.0f );
    add_wall( input, { 0.0f, 1.0f, 0.0f }, { 0.5f, 1.0f, 10.0f } );   // 真ん中で分ける
    auto mesh = nav::build_nav_mesh( input, {}, small_tiles() );
    REQUIRE( mesh );
    entt::registry registry;
    const entt::entity e = add_agent( registry, { -5.0f, 0.0f, 0.0f } );
    nav::set_destination( registry, e, { 5.0f, 0.0f, 0.0f } );
    nav::crowd crowd;
    run_crowd( crowd, registry, *mesh, 6.0f );
    CHECK( nav::status_of( registry, e ) == nav::agent_status::unreachable );
    CHECK( position_of( registry, e ).x < -0.5f );
    CHECK( position_of( registry, e ).x > -1.5f );

    // 壁の無い NavMesh に替えると、待っていたものを探し直して着く
    nav::build_input open;
    add_plane( open, 10.0f );
    auto other = nav::build_nav_mesh( open, {}, small_tiles() );
    REQUIRE( other );
    nav::set_destination( registry, e, { 5.0f, 0.0f, 0.0f } );
    run_crowd( crowd, registry, *other, 6.0f );
    CHECK( nav::status_of( registry, e ) == nav::agent_status::arrived );
}

TEST_CASE( "crowd: character_controller を持つものは transform を動かさず、character_input の速度にする" )
{
    nav::build_input input;
    add_plane( input, 10.0f );
    auto mesh = nav::build_nav_mesh( input, {}, small_tiles() );
    REQUIRE( mesh );
    entt::registry registry;
    const entt::entity e = add_agent( registry, { -5.0f, 0.0f, 0.0f } );
    registry.emplace<physics::character_controller>( e );
    nav::set_destination( registry, e, { 5.0f, 0.0f, 0.0f } );
    nav::crowd crowd;
    run_crowd( crowd, registry, *mesh, 1.0f );
    CHECK( position_of( registry, e ) == glm::vec3( -5.0f, 0.0f, 0.0f ) );
    REQUIRE( registry.all_of<physics::character_input>( e ) );
    const glm::vec3 v = registry.get<physics::character_input>( e ).move_velocity;
    CHECK( v.x > 3.0f );
    CHECK( std::abs( v.z ) < 0.1f );
    CHECK( v.y == 0.0f );
}

TEST_CASE( "crowd: 経路を探す数は 1 回の上限まで(残りは待つ順に次へ)。delta_time が 0 なら動かない" )
{
    nav::build_input input;
    add_plane( input, 10.0f );
    auto mesh = nav::build_nav_mesh( input, {}, small_tiles() );
    REQUIRE( mesh );
    entt::registry registry;
    std::vector<entt::entity> agents;
    for( int i = 0; i < 5; ++i )
    {
        agents.push_back( add_agent( registry, { -5.0f, 0.0f, static_cast<float>( i * 2 - 4 ) } ) );
        nav::set_destination( registry, agents.back(), { 5.0f, 0.0f, static_cast<float>( i * 2 - 4 ) } );
    }
    nav::crowd crowd( { .path_searches_per_update = 2 } );
    crowd.update( registry, &*mesh, 0.0f );
    CHECK( crowd.statistics().path_searches == 2 );
    CHECK( crowd.statistics().waiting == 3 );
    CHECK( nav::status_of( registry, agents[ 0 ] ) == nav::agent_status::moving );   // 先に頼んだもの
    CHECK( nav::status_of( registry, agents[ 4 ] ) == nav::agent_status::waiting );
    CHECK( position_of( registry, agents[ 0 ] ).x == -5.0f );
    crowd.update( registry, &*mesh, 0.0f );
    crowd.update( registry, &*mesh, 0.0f );
    CHECK( crowd.statistics().waiting == 0 );
    CHECK( nav::status_of( registry, agents[ 4 ] ) == nav::agent_status::moving );
    crowd.update( registry, nullptr, 1.0f );   // NavMesh が無ければ何もしない
    CHECK( position_of( registry, agents[ 0 ] ).x == -5.0f );
}

TEST_CASE( "crowd: 1000 体をジョブで動かす(重ならない)" )
{
    nav::build_input input;
    add_plane( input, 60.0f );
    nav::build_settings settings;
    settings.cell_size = 0.3f;
    auto jobs = job::scheduler::create( { .worker_threads = 3 } ).value();
    auto mesh = nav::build_nav_mesh( input, {}, settings, jobs.get() );
    REQUIRE( mesh );
    entt::registry registry;
    std::vector<entt::entity> agents;
    for( int z = 0; z < 25; ++z )   // 左右から 500 体ずつ、反対側へ
    {
        for( int x = 0; x < 20; ++x )
        {
            const float px = -50.0f + static_cast<float>( x ) * 1.5f;
            const float pz = -36.0f + static_cast<float>( z ) * 3.0f;
            agents.push_back( add_agent( registry, { px, 0.0f, pz } ) );
            nav::set_destination( registry, agents.back(), { -px, 0.0f, pz } );
            agents.push_back( add_agent( registry, { -px, 0.0f, pz + 1.5f } ) );
            nav::set_destination( registry, agents.back(), { px, 0.0f, pz + 1.5f } );
        }
    }
    nav::crowd crowd( { .path_searches_per_update = 1000 } );
    float total = 0.0f;
    int frames = 0;
    run_crowd(
        crowd, registry, *mesh, 3.0f,
        [ & ] {
            total += crowd.statistics().milliseconds;
            ++frames;
        },
        jobs.get() );
    CHECK( crowd.statistics().agents == 1000 );
    MESSAGE( "1000 体: 1 回 " << total / static_cast<float>( frames ) << " ms(ASan のビルドでは遅い)" );
    // ひどく重なっているものが無い(近い 2 体の距離。格子で調べる)
    u32 overlapping = 0;
    for( std::size_t i = 0; i < agents.size(); ++i )
    {
        for( std::size_t j = i + 1; j < agents.size(); ++j )
        {
            if( glm::distance( position_of( registry, agents[ i ] ), position_of( registry, agents[ j ] ) ) < mesh->agent().radius )
            {
                ++overlapping;
            }
        }
    }
    CHECK( overlapping < 10 );
}

TEST_CASE( "crowd: nav_agent を登録する(シーンに保存する)" )
{
    scene::component_registry components;
    scene::register_components( components );
    nav::register_components( components );
    CHECK( components.find( "nav_agent" ) != nullptr );
}

// --- 動く障害物 ---

namespace
{
    nav::build_settings dynamic_tiles()
    {
        nav::build_settings settings = small_tiles();
        settings.dynamic_obstacles = true;
        return settings;
    }

    // すべて反映するまで更新する(回数を返す)
    int settle( nav::nav_mesh& mesh, std::vector<nav::tile_coord>& changed, u32 per_update = 64 )
    {
        int calls = 1;
        while( !mesh.obstacles()->update( per_update, &changed ) && calls < 1000 )
        {
            ++calls;
        }
        return calls;
    }

    const nav::obstacle_shape wall_obstacle = nav::box_obstacle{ .center = { 0.0f, 1.0f, 0.0f }, .half_extents = { 0.5f, 1.0f, 6.0f } };
}

TEST_CASE( "動く障害物: 穴を開けると経路が回り込み、外すと戻る。触れたタイルを返す" )
{
    nav::build_input input;
    add_plane( input, 10.0f );
    nav::build_stats stats;
    auto mesh = nav::build_nav_mesh( input, {}, dynamic_tiles(), nullptr, &stats );
    REQUIRE( mesh );
    REQUIRE( mesh->obstacles() != nullptr );
    CHECK( mesh->baked() == nullptr );
    CHECK( stats.tiles == mesh->tiles().size() );
    CHECK( mesh->polygon_count() > 0 );
    const glm::vec3 from( -5.0f, 0.0f, 0.0f );
    const glm::vec3 to( 5.0f, 0.0f, 0.0f );
    CHECK( max_abs_z( nav::nav_query( *mesh ).find_path( from, to ) ) < 0.5f );

    auto id = mesh->obstacles()->add( wall_obstacle );
    REQUIRE( id );
    std::vector<nav::tile_coord> changed;
    settle( *mesh, changed );
    CHECK_FALSE( changed.empty() );
    CHECK( std::ranges::find( changed, mesh->tile_of( glm::vec3( 0.0f ) ) ) != changed.end() );
    CHECK( std::ranges::find( changed, mesh->tile_of( glm::vec3( 9.0f, 0.0f, 9.0f ) ) ) == changed.end() );   // 遠いタイルは触れない
    nav::nav_query query( *mesh );
    const nav::nav_path around = query.find_path( from, to );
    REQUIRE( around.complete );
    CHECK( max_abs_z( around ) > 6.0f );   // 箱 + エージェントの半径の外

    mesh->obstacles()->remove( *id );
    changed.clear();
    settle( *mesh, changed );
    CHECK_FALSE( changed.empty() );
    CHECK( max_abs_z( nav::nav_query( *mesh ).find_path( from, to ) ) < 0.5f );

    // 円柱でも穴が開く
    REQUIRE( mesh->obstacles()->add( nav::cylinder_obstacle{ .bottom = { 0.0f, 0.0f, 0.0f }, .radius = 1.0f, .height = 2.0f } ) );
    settle( *mesh, changed );
    CHECK_FALSE( nav::nav_query( *mesh, { .search_extent = { 0.5f, 2.0f, 0.5f } } ).nearest_point( glm::vec3( 0.0f ) ) );
}

TEST_CASE( "動く障害物: 1 回の更新で作り直すタイルは上限まで" )
{
    nav::build_input input;
    add_plane( input, 10.0f );
    auto mesh = nav::build_nav_mesh( input, {}, dynamic_tiles() );
    REQUIRE( mesh );
    REQUIRE( mesh->obstacles()->add( wall_obstacle ) );   // 中央のいくつかのタイルに触れる
    std::vector<nav::tile_coord> changed;
    CHECK_FALSE( mesh->obstacles()->update( 1, &changed ) );
    CHECK( changed.empty() );   // 終わるまで返さない
    const int calls = settle( *mesh, changed, 1 );
    CHECK( calls >= 2 );
    CHECK( changed.size() >= 2 );
}

TEST_CASE( "動く障害物: .nnav に中間データを書いて読むと同じ。違うバージョンは読まない。静的な NavMesh には穴を開けない" )
{
    nav::build_input input;
    add_plane( input, 10.0f );
    auto mesh = nav::build_nav_mesh( input, {}, dynamic_tiles() );
    REQUIRE( mesh );
    const std::vector<std::byte> file = mesh->write();
    auto loaded = nav::nav_mesh::read( file );
    REQUIRE( loaded );
    REQUIRE( loaded->obstacles() != nullptr );
    CHECK( loaded->settings().dynamic_obstacles );
    CHECK( loaded->tiles() == mesh->tiles() );
    CHECK( loaded->polygon_count() == mesh->polygon_count() );
    CHECK( loaded->write() == file );
    CHECK( loaded->obstacles()->add( wall_obstacle ) );

    // 違うバージョンは読まない
    auto still = nav::build_nav_mesh( wall_scene(), {}, small_tiles() );
    REQUIRE( still );
    std::vector<std::byte> other = still->write();
    const u32 next_version = nav::nav_format::version + 1;
    std::memcpy( other.data() + 4, &next_version, 4 );
    CHECK_FALSE( nav::nav_mesh::read( other ) );

    CHECK( still->obstacles() == nullptr );   // 静的な NavMesh には穴を開けない
    CHECK_FALSE( nav::build_tile( input, *mesh, { 0, 0 } ) );   // 動く障害物の NavMesh は 1 枚ずつ作り直せない
}

TEST_CASE( "nav_world: 止まった障害物は carve_delay の後に穴を開け、エージェントは回り込む。動けば穴を戻し、消せば戻す" )
{
    nav::build_input input;
    add_plane( input, 10.0f );
    auto baked = nav::build_nav_mesh( input, {}, dynamic_tiles() );
    REQUIRE( baked );
    entt::registry registry;
    const entt::entity box = registry.create();
    registry.emplace<scene::transform>( box, scene::transform{ .position = glm::vec3( 0.0f, 1.0f, 0.0f ) } );
    registry.emplace<nav::nav_obstacle>( box, nav::nav_obstacle{ .shape = nav::obstacle_box_shape{ .half_extents = { 0.5f, 1.0f, 6.0f } }, .carve_delay = 0.2f } );
    const entt::entity agent = add_agent( registry, { -5.0f, 0.0f, 0.0f } );

    nav::nav_world world;
    world.update( registry, &*baked, 1.0f / 30.0f );
    REQUIRE( world.mesh() != nullptr );
    CHECK( world.mesh() != &*baked );   // 穴を開けるコピー
    CHECK( world.carved_obstacles() == 0 );   // まだ止まった時間が足りない
    for( int i = 0; i < 10; ++i )
    {
        world.update( registry, &*baked, 1.0f / 30.0f );
    }
    CHECK( world.carved_obstacles() == 1 );
    CHECK( world.obstacles_up_to_date() );
    CHECK( baked->polygon_count() > 0 );

    nav::set_destination( registry, agent, { 5.0f, 0.0f, 0.0f } );
    float max_z = 0.0f;
    for( int i = 0; i < 12 * 30 && nav::status_of( registry, agent ) != nav::agent_status::arrived; ++i )
    {
        world.update( registry, &*baked, 1.0f / 30.0f );
        max_z = std::max( max_z, std::abs( position_of( registry, agent ).z ) );
    }
    CHECK( nav::status_of( registry, agent ) == nav::agent_status::arrived );
    CHECK( max_z > 6.0f );

    // 動かすと穴を戻す
    registry.patch<scene::transform>( box, []( scene::transform& t ) { t.position.x += 1.0f; } );
    world.update( registry, &*baked, 1.0f / 30.0f );
    CHECK( world.carved_obstacles() == 0 );
    for( int i = 0; i < 10; ++i )
    {
        world.update( registry, &*baked, 1.0f / 30.0f );
    }
    CHECK( world.carved_obstacles() == 1 );
    registry.destroy( box );
    world.update( registry, &*baked, 1.0f / 30.0f );
    CHECK( world.carved_obstacles() == 0 );
    for( int i = 0; i < 5; ++i )
    {
        world.update( registry, &*baked, 1.0f / 30.0f );
    }
    CHECK( world.obstacles_up_to_date() );
    CHECK( nav::nav_query( *world.mesh(), { .search_extent = { 0.3f, 2.0f, 0.3f } } ).nearest_point( glm::vec3( 1.0f, 0.0f, 0.0f ) ) );
}

TEST_CASE( "nav_world: clear() で焼いた NavMesh の参照・コピーと穴・障害物の記録・群衆を消す(シーンを閉じる・再生を止める)" )
{
    nav::build_input input;
    add_plane( input, 10.0f );
    auto baked = nav::build_nav_mesh( input, {}, dynamic_tiles() );
    REQUIRE( baked );
    entt::registry registry;
    const entt::entity box = registry.create();
    registry.emplace<scene::transform>( box, scene::transform{ .position = glm::vec3( 0.0f, 1.0f, 0.0f ) } );
    registry.emplace<nav::nav_obstacle>( box, nav::nav_obstacle{ .shape = nav::obstacle_box_shape{ .half_extents = { 0.5f, 1.0f, 2.0f } }, .carve_delay = 0.0f } );
    const entt::entity agent = add_agent( registry, { -5.0f, 0.0f, 0.0f } );
    nav::set_destination( registry, agent, { 5.0f, 0.0f, 0.0f } );

    nav::nav_world world;
    nav::crowd& agents = world.crowd();
    for( int i = 0; i < 5; ++i )
    {
        world.update( registry, &*baked, 1.0f / 30.0f );
    }
    REQUIRE( world.mesh() != nullptr );
    CHECK( world.carved_obstacles() == 1 );
    CHECK( agents.statistics().agents == 1 );

    registry.clear();   // シーンを閉じる
    world.clear();
    CHECK( world.mesh() == nullptr );
    CHECK( world.carved_obstacles() == 0 );
    CHECK( world.obstacles_up_to_date() );
    CHECK( &world.crowd() == &agents );   // 参照はそのまま
    CHECK( agents.statistics().agents == 0 );

    // 同じ NavMesh のシーンを読み直しても、コピーを作り直して続けられる
    const entt::entity again = registry.create();
    registry.emplace<scene::transform>( again, scene::transform{ .position = glm::vec3( 0.0f, 1.0f, 0.0f ) } );
    registry.emplace<nav::nav_obstacle>( again, nav::nav_obstacle{ .shape = nav::obstacle_box_shape{ .half_extents = { 0.5f, 1.0f, 2.0f } }, .carve_delay = 0.0f } );
    world.update( registry, &*baked, 1.0f / 30.0f );
    REQUIRE( world.mesh() != nullptr );
    CHECK( world.mesh() != &*baked );
    CHECK( world.carved_obstacles() == 1 );
}

TEST_CASE( "nav_world: 動いている障害物はエージェントが避ける(静的な NavMesh でも)" )
{
    nav::build_input input;
    add_plane( input, 10.0f );
    auto baked = nav::build_nav_mesh( input, {}, small_tiles() );
    REQUIRE( baked );
    entt::registry registry;
    const entt::entity cart = registry.create();   // 右から左へ、エージェントに向かって進む円柱
    registry.emplace<scene::transform>( cart, scene::transform{ .position = glm::vec3( 5.0f, 0.0f, 0.0f ) } );
    registry.emplace<nav::nav_obstacle>( cart, nav::nav_obstacle{ .shape = nav::obstacle_cylinder_shape{ .radius = 0.6f } } );
    const entt::entity agent = add_agent( registry, { -5.0f, 0.0f, 0.0f } );
    nav::set_destination( registry, agent, { 5.0f, 0.0f, 0.0f } );
    nav::nav_world world;
    CHECK( world.mesh() == nullptr );
    float closest = 100.0f;
    for( int i = 0; i < 6 * 30; ++i )
    {
        registry.patch<scene::transform>( cart, []( scene::transform& t ) { t.position.x -= 2.0f / 30.0f; } );
        world.update( registry, &*baked, 1.0f / 30.0f );
        closest = std::min( closest, glm::distance( position_of( registry, agent ), position_of( registry, cart ) ) );
    }
    CHECK( world.mesh() == &*baked );   // 静的なものはそのまま
    CHECK( world.carved_obstacles() == 0 );
    CHECK( closest > ( 0.6f + baked->agent().radius ) * 0.85f );
}

// --- off-mesh link ---

namespace
{
    void add_rect( nav::build_input& input, float x0, float x1, float z0, float z1, float y = 0.0f )
    {
        const u32 base = static_cast<u32>( input.vertices.size() );
        input.vertices.insert( input.vertices.end(), { { x0, y, z0 }, { x1, y, z0 }, { x1, y, z1 }, { x0, y, z1 } } );
        input.indices.insert( input.indices.end(), { base, base + 2, base + 1, base, base + 3, base + 2 } );
    }

    // x < -1 と x > 1 の 2 つの床(間は 2 m の溝)
    nav::build_input islands( std::vector<nav::off_mesh_link> links = {} )
    {
        nav::build_input input;
        add_rect( input, -10.0f, -1.0f, -5.0f, 5.0f );
        add_rect( input, 1.0f, 10.0f, -5.0f, 5.0f );
        input.links = std::move( links );
        return input;
    }

    const nav::off_mesh_link jump_link{ .start = { -1.6f, 0.0f, 0.0f }, .end = { 1.6f, 0.0f, 0.0f }, .radius = 0.4f };
}

TEST_CASE( "off-mesh link: 溝を跳んで渡る経路。片方向なら逆には渡らない。エリアを外せば渡らない" )
{
    const glm::vec3 left( -6.0f, 0.0f, 2.0f );
    const glm::vec3 right( 6.0f, 0.0f, -2.0f );
    auto without = nav::build_nav_mesh( islands(), {}, small_tiles() );
    REQUIRE( without );
    CHECK_FALSE( nav::nav_query( *without ).find_path( left, right ).complete );

    auto mesh = nav::build_nav_mesh( islands( { jump_link } ), {}, small_tiles() );
    REQUIRE( mesh );
    REQUIRE( mesh->links().size() == 1 );
    CHECK( mesh->links()[ 0 ] == jump_link );
    nav::nav_query query( *mesh );
    const nav::nav_path path = query.find_path( left, right );
    REQUIRE( path.complete );
    REQUIRE( path.links.size() == 1 );
    const nav::path_link& link = path.links[ 0 ];
    CHECK( link.kind == nav::link_kind::jump );
    REQUIRE( link.corner + 1 < path.points.size() );
    CHECK( glm::distance( path.points[ link.corner ], jump_link.start ) < 0.5f );
    CHECK( glm::distance( path.points[ link.corner + 1 ], jump_link.end ) < 0.5f );
    CHECK( query.find_path( right, left ).complete );   // 双方向

    nav::off_mesh_link one_way = jump_link;
    one_way.bidirectional = false;
    one_way.kind = nav::link_kind::walk;
    auto directed = nav::build_nav_mesh( islands( { one_way } ), {}, small_tiles() );
    REQUIRE( directed );
    nav::nav_query directed_query( *directed );
    CHECK( directed_query.find_path( left, right ).complete );
    CHECK( directed_query.find_path( left, right ).links[ 0 ].kind == nav::link_kind::walk );
    CHECK_FALSE( directed_query.find_path( right, left ).complete );

    nav::off_mesh_link special = jump_link;
    special.area = 5;
    auto areas = nav::build_nav_mesh( islands( { special } ), {}, small_tiles() );
    REQUIRE( areas );
    nav::query_filter no_jumping;
    no_jumping.exclude( 5 );
    CHECK( nav::nav_query( *areas ).find_path( left, right ).complete );
    CHECK_FALSE( nav::nav_query( *areas ).find_path( left, right, no_jumping ).complete );
}

TEST_CASE( "off-mesh link: 動く障害物の NavMesh でも渡れ、.nnav に残る" )
{
    nav::build_settings settings = small_tiles();
    settings.dynamic_obstacles = true;
    auto mesh = nav::build_nav_mesh( islands( { jump_link } ), {}, settings );
    REQUIRE( mesh );
    CHECK( nav::nav_query( *mesh ).find_path( { -6.0f, 0.0f, 0.0f }, { 6.0f, 0.0f, 0.0f } ).complete );
    auto loaded = nav::nav_mesh::read( mesh->write() );
    REQUIRE( loaded );
    REQUIRE( loaded->links().size() == 1 );
    CHECK( loaded->links()[ 0 ] == jump_link );
    CHECK( nav::nav_query( *loaded ).find_path( { -6.0f, 0.0f, 0.0f }, { 6.0f, 0.0f, 0.0f } ).complete );

    auto still = nav::build_nav_mesh( islands( { jump_link } ), {}, small_tiles() );
    REQUIRE( still );
    auto again = nav::nav_mesh::read( still->write() );
    REQUIRE( again );
    CHECK( again->links().size() == 1 );
    CHECK( nav::nav_query( *again ).find_path( { -6.0f, 0.0f, 0.0f }, { 6.0f, 0.0f, 0.0f } ).complete );
}

TEST_CASE( "crowd: link の始点で on_link になり、放物線で跳んで渡り、目的地に着く" )
{
    auto mesh = nav::build_nav_mesh( islands( { jump_link } ), {}, small_tiles() );
    REQUIRE( mesh );
    entt::registry registry;
    const entt::entity e = add_agent( registry, { -6.0f, 0.0f, 0.0f } );
    nav::set_destination( registry, e, { 6.0f, 0.0f, 0.0f } );
    nav::crowd crowd;
    crowd.update( registry, &*mesh, 0.0f );   // 経路だけ
    const std::vector<nav::path_corner>& corners = registry.get<nav::nav_agent_state>( e ).path;
    REQUIRE( std::ranges::count_if( corners, []( const nav::path_corner& c ) { return c.link.has_value(); } ) == 1 );
    const auto landing = std::ranges::find_if( corners, []( const nav::path_corner& c ) { return c.link.has_value(); } );
    CHECK( *landing->link == nav::link_kind::jump );
    CHECK( glm::distance( landing->position, jump_link.end ) < 0.5f );   // 渡って着く角
    bool seen_link = false;
    float highest = 0.0f;
    run_crowd( crowd, registry, *mesh, 8.0f, [ & ] {
        const nav::nav_agent_state& state = registry.get<nav::nav_agent_state>( e );
        if( state.status == nav::agent_status::on_link )
        {
            seen_link = true;
            CHECK( state.link == nav::link_kind::jump );
            highest = std::max( highest, position_of( registry, e ).y );
        }
        else
        {
            CHECK_FALSE( state.link.has_value() );
            const float x = position_of( registry, e ).x;
            CHECK( std::abs( x ) > 1.0f );   // 渡っていない間は溝の上にいない
        }
    } );
    CHECK( seen_link );
    CHECK( highest > 0.25f );
    CHECK( nav::status_of( registry, e ) == nav::agent_status::arrived );
    CHECK( glm::distance( position_of( registry, e ), glm::vec3( 6.0f, 0.0f, 0.0f ) ) < 0.3f );
}

TEST_CASE( "link_point: 跳ぶものは放物線(真ん中が一番高い)、ほかはまっすぐ" )
{
    const glm::vec3 from( 0.0f, 0.0f, 0.0f );
    const glm::vec3 to( 4.0f, 0.0f, 0.0f );
    CHECK( nav::link_point( from, to, nav::link_kind::jump, 0.0f ) == from );
    CHECK( nav::link_point( from, to, nav::link_kind::jump, 1.0f ) == to );
    CHECK( nav::link_point( from, to, nav::link_kind::jump, 0.5f ).y == doctest::Approx( 1.0f ) );   // 水平 4 m の 1/4
    CHECK( nav::link_point( from, to, nav::link_kind::walk, 0.5f ) == glm::vec3( 2.0f, 0.0f, 0.0f ) );
    CHECK( nav::link_point( from, to, nav::link_kind::climb, 0.25f ) == glm::vec3( 1.0f, 0.0f, 0.0f ) );
}

TEST_CASE( "crowd: 経路は最後に頼んだ順に探す(頼み直したものは後ろへ)。stop() で待つのをやめる" )
{
    nav::build_input input;
    add_plane( input, 10.0f );
    auto mesh = nav::build_nav_mesh( input, {}, small_tiles() );
    REQUIRE( mesh );
    entt::registry registry;
    const entt::entity a = add_agent( registry, { -2.0f, 0.0f, 0.0f } );
    const entt::entity b = add_agent( registry, { 2.0f, 0.0f, 0.0f } );
    const entt::entity c = add_agent( registry, { 0.0f, 0.0f, 2.0f } );
    nav::set_destination( registry, a, { -4.0f, 0.0f, 0.0f } );
    nav::set_destination( registry, b, { 4.0f, 0.0f, 0.0f } );
    nav::set_destination( registry, c, { 0.0f, 0.0f, 4.0f } );
    nav::set_destination( registry, a, { -5.0f, 0.0f, 0.0f } );   // 頼み直した: b・c の後
    nav::stop( registry, c );
    nav::crowd crowd( { .path_searches_per_update = 1 } );
    crowd.update( registry, &*mesh, 0.0f );
    CHECK( nav::status_of( registry, b ) == nav::agent_status::moving );
    CHECK( nav::status_of( registry, a ) == nav::agent_status::waiting );
    CHECK( nav::status_of( registry, c ) == nav::agent_status::idle );
    CHECK( crowd.statistics().waiting == 1 );
    crowd.update( registry, &*mesh, 0.0f );
    CHECK( nav::status_of( registry, a ) == nav::agent_status::moving );
    CHECK( registry.get<nav::nav_agent_state>( a ).path.back().position.x == doctest::Approx( -5.0f ).epsilon( 0.05 ) );
}

TEST_CASE( "nav_mesh::clone(): 同じタイル・link・GUID を持ち、コピーに開けた穴は元に影響しない" )
{
    auto still = nav::build_nav_mesh( islands( { jump_link } ), {}, small_tiles() );
    REQUIRE( still );
    auto still_copy = still->clone();
    REQUIRE( still_copy );
    CHECK( still_copy->baked() != nullptr );
    CHECK( still_copy->write() == still->write() );

    nav::build_settings settings = small_tiles();
    settings.dynamic_obstacles = true;
    auto mesh = nav::build_nav_mesh( islands( { jump_link } ), {}, settings );
    REQUIRE( mesh );
    auto copy = mesh->clone();
    REQUIRE( copy );
    REQUIRE( copy->obstacles() != nullptr );
    CHECK( copy->write() == mesh->write() );
    CHECK( copy->links().size() == 1 );
    const u32 polygons = mesh->polygon_count();
    REQUIRE( copy->obstacles()->add( nav::cylinder_obstacle{ .bottom = { -6.0f, 0.0f, 0.0f }, .radius = 2.0f, .height = 2.0f } ) );
    test::pump_until( [ & ] { return copy->obstacles()->update( 64 ); }, [] {} );
    CHECK( mesh->polygon_count() == polygons );
    CHECK( nav::nav_query( *mesh, { .search_extent = { 0.5f, 2.0f, 0.5f } } ).nearest_point( { -6.0f, 0.0f, 0.0f } ) );
    CHECK_FALSE( nav::nav_query( *copy, { .search_extent = { 0.5f, 2.0f, 0.5f } } ).nearest_point( { -6.0f, 0.0f, 0.0f } ) );
}

TEST_CASE( "シーンの nav_link: 終点のエンティティか end_offset(ローカル)" )
{
    entt::registry registry;
    const entt::entity a = registry.create();
    registry.emplace<scene::transform>( a, scene::transform{ .position = glm::vec3( 1.0f, 0.0f, 0.0f ), .scale = glm::vec3( 2.0f ) } );
    registry.emplace<nav::nav_link>( a, nav::nav_link{ .end_offset = { 0.0f, 0.0f, 1.0f }, .kind = nav::link_kind::climb } );
    const entt::entity target = registry.create();
    registry.emplace<scene::transform>( target, scene::transform{ .position = glm::vec3( 5.0f, 3.0f, 5.0f ) } );
    const entt::entity b = registry.create();
    registry.emplace<scene::transform>( b );
    registry.emplace<nav::nav_link>( b, nav::nav_link{ .end = target, .bidirectional = false } );

    std::vector<nav::off_mesh_link> links = nav::collect_links( registry );
    REQUIRE( links.size() == 2 );
    std::ranges::sort( links, []( const auto& x, const auto& y ) { return x.start.x > y.start.x; } );
    CHECK( links[ 0 ].start == glm::vec3( 1.0f, 0.0f, 0.0f ) );
    CHECK( links[ 0 ].end == glm::vec3( 1.0f, 0.0f, 2.0f ) );   // 拡大 2
    CHECK( links[ 0 ].kind == nav::link_kind::climb );
    CHECK( links[ 1 ].end == glm::vec3( 5.0f, 3.0f, 5.0f ) );
    CHECK_FALSE( links[ 1 ].bidirectional );

    registry.destroy( target );   // 終点が消えたら end_offset
    links = nav::collect_links( registry );
    REQUIRE( links.size() == 2 );
    CHECK( nav::collect_build_input( registry ).links.size() == 2 );
}
