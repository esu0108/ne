// 地形(ne_terrain): 高さと変更の記録、LOD の木と選び方、ブラックボードの CPU の値、ne.terrain・ne.terrain_shadows

#include "renderer_fixture.h"

#include "ne/scene/camera.h"
#include "ne/terrain/brush.h"
#include "ne/terrain/cell_paint.h"
#include "ne/terrain/far_layer.h"
#include "ne/terrain/gpu_shallow_water.h"
#include "ne/terrain/gpu_terrain.h"
#include "ne/terrain/height_field.h"
#include "ne/terrain/lod_tree.h"
#include "ne/terrain/material.h"
#include "ne/terrain/raycast.h"
#include "ne/terrain/render_features.h"

#include "interop/terrain.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <format>
#include <map>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

namespace
{
    // 全部が見える視錐台(平面が常に内側)
    math::frustum everything()
    {
        math::frustum f;
        f.planes.fill( glm::vec4( 0.0f, 0.0f, 0.0f, 1.0f ) );
        return f;
    }

    terrain::height_field sloped_field( u32 cells )
    {
        terrain::height_field field( { .cells_x = cells, .cells_z = cells, .spacing = 2.0f } );
        field.modify( field.bounds(), []( u32 x, u32 z, float& h ) { h = float( x ) * 0.5f + float( z ) * 0.25f; } );
        (void)field.take_changes();
        return field;
    }

    // ノードどうしが重ならず、地形を隙間なく覆うか(地形の外にはみ出した分は数えない)
    double covered_area( const std::vector<terrain::lod_node>& nodes, glm::vec2 size )
    {
        double area = 0.0;
        for( const terrain::lod_node& node : nodes )
        {
            const glm::vec2 hi = glm::min( node.origin + node.size, size );
            area += double( hi.x - node.origin.x ) * double( hi.y - node.origin.y );
        }
        return area;
    }
}

TEST_CASE( "terrain::height_field: 高さ・双線形・法線、変わったタイルの記録" )
{
    terrain::height_field field( { .cells_x = 100, .cells_z = 70, .spacing = 2.0f, .origin = { 10.0f, 20.0f } } );
    CHECK( field.samples_x() == 101 );
    CHECK( field.samples_z() == 71 );
    CHECK( field.size() == glm::vec2( 200.0f, 140.0f ) );
    CHECK( field.tiles_x() == 4 );   // 32 + 32 + 32 + 4
    CHECK( field.tiles_z() == 3 );

    // 作った直後は全部を送り直す
    terrain::height_field_changes changes = field.take_changes();
    CHECK( changes.reset );
    CHECK( changes.tiles.empty() );
    CHECK( field.take_changes().empty() );

    field.modify( field.bounds(), []( u32 x, u32 z, float& h ) { h = float( x ) + 100.0f * float( z ); } );
    CHECK( field.sample( 3, 2 ) == doctest::Approx( 203.0f ) );
    CHECK( field.sample( 500, 0 ) == doctest::Approx( 100.0f ) );   // 範囲の外は端
    // ワールド (13, 22) はサンプル (1.5, 1) の間
    CHECK( field.height_at( { 13.0f, 22.0f } ) == doctest::Approx( 101.5f ) );
    CHECK( field.height_at( { 0.0f, 0.0f } ) == doctest::Approx( 0.0f ) );   // 範囲の外は端
    const glm::vec3 n = field.normal_at( { 60.0f, 60.0f } );
    CHECK( n.y > 0.0f );
    CHECK( n.x < 0.0f );   // x の向きに上る(1 m で 0.5 m)
    CHECK( n.z < 0.0f );

    changes = field.take_changes();
    CHECK_FALSE( changes.reset );
    CHECK( changes.tiles.size() == 12 );

    // タイルの境目のサンプル(x = 32)は両隣のタイル
    field.set( 32, 5, 1.0f );
    changes = field.take_changes();
    CHECK( changes.tiles == std::vector<u32>{ 0, 1 } );
    // 角(32, 32)は 4 つ
    field.set( 32, 32, 1.0f );
    CHECK( field.take_changes().tiles == std::vector<u32>{ 0, 1, 4, 5 } );
    // 端のタイルが覆うサンプル
    const terrain::sample_rect last = field.tile_samples( 11 );
    CHECK( last.x0 == 96 );
    CHECK( last.x1 == 101 );
    CHECK( last.z0 == 64 );
    CHECK( last.z1 == 71 );
}

TEST_CASE( "terrain::lod_tree: 高さの最小・最大と、変わったタイルからの更新" )
{
    terrain::height_field field = sloped_field( 256 );   // 8 × 8 タイル
    terrain::lod_tree tree;
    tree.rebuild( field );
    REQUIRE( tree.level_count() == 4 );   // 8 → 4 → 2 → 1
    CHECK( tree.nodes_x( 0 ) == 8 );
    CHECK( tree.nodes_x( 3 ) == 1 );
    // タイル (1, 0) はサンプル x 32〜64、z 0〜32
    CHECK( tree.height_range( 0, 1, 0 ).x == doctest::Approx( 16.0f ) );
    CHECK( tree.height_range( 0, 1, 0 ).y == doctest::Approx( 32.0f + 8.0f ) );
    CHECK( tree.height_range( 3, 0, 0 ).x == doctest::Approx( 0.0f ) );
    CHECK( tree.height_range( 3, 0, 0 ).y == doctest::Approx( 128.0f + 64.0f ) );

    // 山を作ると、そのタイルと先祖の最大が上がる
    field.modify( { 100, 100, 103, 103 }, []( u32, u32, float& h ) { h = 1000.0f; } );
    tree.update( field, field.take_changes().tiles );
    CHECK( tree.height_range( 0, 3, 3 ).y == doctest::Approx( 1000.0f ) );
    CHECK( tree.height_range( 3, 0, 0 ).y == doctest::Approx( 1000.0f ) );
    CHECK( tree.height_range( 0, 0, 0 ).y < 100.0f );
}

TEST_CASE( "terrain::lod_tree: 選んだノードは地形を隙間なく覆い、近くは細かく、隣どうしの LOD の差は 1 まで" )
{
    terrain::height_field field( { .cells_x = 5120, .cells_z = 5120, .spacing = 2.0f } );   // 10 km 四方(平ら)
    terrain::lod_tree tree;
    tree.rebuild( field );
    CHECK( tree.level_count() == 9 );   // 160 タイル → 1

    const glm::vec3 eye( 3000.0f, 20.0f, 7000.0f );
    std::vector<terrain::lod_node> nodes;
    tree.select( { .lod_position = eye, .frustum = everything(), .settings = {} }, nodes );
    REQUIRE( !nodes.empty() );
    CHECK( covered_area( nodes, field.size() ) == doctest::Approx( 10240.0 * 10240.0 ) );
    CHECK( nodes.size() < 1000 );

    // 視点の真下のノードは LOD 0
    const auto at = [ & ]( glm::vec2 p ) -> const terrain::lod_node* {
        for( const terrain::lod_node& node : nodes )
        {
            if( p.x >= node.origin.x && p.y >= node.origin.y && p.x < node.origin.x + node.size && p.y < node.origin.y + node.size )
            {
                return &node;
            }
        }
        return nullptr;
    };
    REQUIRE( at( { eye.x, eye.z } ) );
    CHECK( at( { eye.x, eye.z } )->level == 0 );
    REQUIRE( at( { 10000.0f, 100.0f } ) );
    CHECK( at( { 10000.0f, 100.0f } )->level >= 4 );

    // 隣り合うノード(辺の中点のすぐ外)の LOD の差は 1 まで(継ぎ目に隙間ができない条件)
    int checked = 0;
    for( const terrain::lod_node& node : nodes )
    {
        const glm::vec2 c = node.origin + node.size * 0.5f;
        for( const glm::vec2 d : { glm::vec2( 1, 0 ), glm::vec2( -1, 0 ), glm::vec2( 0, 1 ), glm::vec2( 0, -1 ) } )
        {
            const terrain::lod_node* other = at( c + d * ( node.size * 0.5f + 0.5f ) );
            if( other )
            {
                CHECK( std::abs( int( other->level ) - int( node.level ) ) <= 1 );
                ++checked;
            }
        }
    }
    CHECK( checked > 100 );

    // 視錐台の外は描かない(x < 3000 の半分だけを見る)
    std::vector<terrain::lod_node> half;
    math::frustum f = everything();
    f.planes[ 0 ] = { -1.0f, 0.0f, 0.0f, 3000.0f };   // x <= 3000
    tree.select( { .lod_position = eye, .frustum = f, .settings = {} }, half );
    CHECK( half.size() < nodes.size() );
    for( const terrain::lod_node& node : half )
    {
        CHECK( node.origin.x <= 3000.0f );
    }
}

TEST_CASE( "terrain::lod_tree: 穴の縁より内側に収まるノードは選ばず、穴の外と縁に触れるノードは選ぶ" )
{
    terrain::height_field field( { .cells_x = 1024, .cells_z = 1024, .spacing = 16.0f } );   // 16 km 四方(遠景の層)
    terrain::lod_tree tree;
    tree.rebuild( field );
    const glm::vec2 hole_min( 4096.0f ), hole_max( 12288.0f );   // 真ん中の 8 km
    const glm::vec3 eye( 8000.0f, 300.0f, 8000.0f );
    const terrain::lod_settings settings{ .detail_distance = 256.0f * 8.0f };
    std::vector<terrain::lod_node> all;
    std::vector<terrain::lod_node> holed;
    tree.select( { .lod_position = eye, .frustum = everything(), .settings = settings }, all );
    tree.select( { .lod_position = eye, .frustum = everything(), .settings = settings, .hole_min = hole_min, .hole_max = hole_max }, holed );
    REQUIRE_FALSE( holed.empty() );
    CHECK( holed.size() < all.size() );
    int touching = 0;
    double outside = 0.0;   // 穴の外の面積
    for( const terrain::lod_node& node : holed )
    {
        const glm::vec2 lo = node.origin, hi = node.origin + node.size;
        CHECK_FALSE( ( lo.x > hole_min.x && lo.y > hole_min.y && hi.x < hole_max.x && hi.y < hole_max.y ) );
        const bool inside = lo.x >= hole_min.x && lo.y >= hole_min.y && hi.x <= hole_max.x && hi.y <= hole_max.y;
        touching += inside ? 1 : 0;   // 穴の中だが縁に触れる(スカートの三角形)
        if( !inside )
        {
            outside += double( node.size ) * double( node.size );
        }
    }
    CHECK( touching > 0 );
    const double hole_area = double( hole_max.x - hole_min.x ) * double( hole_max.y - hole_min.y );
    CHECK( outside == doctest::Approx( 16384.0 * 16384.0 - hole_area ) );   // 穴の外は隙間なく覆う(ノードは穴の縁で分かれる)
}

TEST_CASE( "terrain::far_layer_aligned_spacing: 遠景の層の頂点が内側の層の縁でそろう一番大きな間隔" )
{
    const terrain::height_field_desc main_terrain{ .cells_x = 5120, .cells_z = 5120, .spacing = 2.0f };   // 10.24 km
    const terrain::height_field_desc band{ .cells_x = 1152, .cells_z = 1152, .spacing = 16.0f, .origin = { -4096.0f, -4096.0f } };
    const terrain::height_field_desc outer{ .cells_x = 1600, .cells_z = 1600, .spacing = 64.0f, .origin = { -45056.0f, -45056.0f } };
    // 縁と原点の差(4096 m・14336 m)と内側の大きさ(10240 m)が 2048 m の倍数 → 間隔 1024 m まで(偶数・奇数もそろう)
    CHECK( terrain::far_layer_aligned_spacing( main_terrain, band ) == 1024.0f );
    CHECK( terrain::far_layer_aligned_spacing( band, outer ) == 1024.0f );
    // 原点が 4000 m だと 32 m の倍数まで → 16 m まで
    CHECK( terrain::far_layer_aligned_spacing( main_terrain, { .cells_x = 1140, .cells_z = 1140, .spacing = 16.0f, .origin = { -4000.0f, -4000.0f } } ) == 16.0f );
    // サンプルの間隔でもそろわない・間隔の比が 2 の累乗でない
    CHECK( terrain::far_layer_aligned_spacing( main_terrain, { .cells_x = 1152, .cells_z = 1152, .spacing = 16.0f, .origin = { -4104.0f, -4096.0f } } ) == 0.0f );
    CHECK( terrain::far_layer_aligned_spacing( main_terrain, { .cells_x = 1000, .cells_z = 1000, .spacing = 12.0f, .origin = { -4092.0f, -4092.0f } } ) == 0.0f );
}

TEST_CASE( "terrain::lod_range_of: LOD ごとに 2 倍、寄せる幅" )
{
    const terrain::lod_settings settings{ .detail_distance = 100.0f, .morph_ratio = 0.25f };
    CHECK( terrain::lod_range_of( settings, 0 ).morph_end == doctest::Approx( 100.0f ) );
    CHECK( terrain::lod_range_of( settings, 0 ).morph_start == doctest::Approx( 75.0f ) );
    CHECK( terrain::lod_range_of( settings, 3 ).morph_end == doctest::Approx( 800.0f ) );
}

TEST_CASE( "terrain::raycast: 描くのと同じ三角形に当て、外れ・遠すぎ・下からも扱う" )
{
    terrain::height_field field = sloped_field( 256 );   // h = 0.5 x + 0.25 z(サンプルの番号)。平面なので三角形の分け方によらない
    terrain::lod_tree tree;
    tree.rebuild( field );
    const auto plane = [ & ]( glm::vec2 p ) { return 0.25f * p.x + 0.125f * p.y; };   // ワールド(2 m 間隔)

    // 真下へ
    auto hit = terrain::raycast( field, tree, { 101.0f, 1000.0f, 203.0f }, { 0.0f, -1.0f, 0.0f } );
    REQUIRE( hit );
    CHECK( hit->position.x == doctest::Approx( 101.0f ) );
    CHECK( hit->position.z == doctest::Approx( 203.0f ) );
    CHECK( hit->position.y == doctest::Approx( plane( { 101.0f, 203.0f } ) ).epsilon( 1e-4 ) );
    CHECK( hit->distance == doctest::Approx( 1000.0f - hit->position.y ) );
    CHECK( hit->cell_x == 50 );
    CHECK( hit->cell_z == 101 );
    CHECK( hit->normal.y > 0.0f );

    // 斜めに、いくつものタイルをまたいで(長さ 1 でない向き)
    const glm::vec3 origin( 10.0f, 300.0f, 10.0f );
    const glm::vec3 direction( 3.0f, -1.0f, 2.0f );
    hit = terrain::raycast( field, tree, origin, direction );
    REQUIRE( hit );
    CHECK( hit->position.y == doctest::Approx( plane( { hit->position.x, hit->position.z } ) ).epsilon( 1e-3 ) );
    CHECK( glm::length( origin + direction * hit->distance - hit->position ) < 1e-2f );
    CHECK( hit->position.x > 100.0f );   // 何タイルも先

    // 地形の外・上を向く・遠すぎる
    CHECK_FALSE( terrain::raycast( field, tree, { -100.0f, 10.0f, -100.0f }, { -1.0f, -0.1f, 0.0f } ) );
    CHECK_FALSE( terrain::raycast( field, tree, { 100.0f, 500.0f, 100.0f }, { 0.0f, 1.0f, 0.0f } ) );
    CHECK_FALSE( terrain::raycast( field, tree, { 101.0f, 1000.0f, 203.0f }, { 0.0f, -1.0f, 0.0f }, 100.0f ) );
    // 地面の下から上へ(両面)
    hit = terrain::raycast( field, tree, { 101.0f, -50.0f, 203.0f }, { 0.0f, 1.0f, 0.0f } );
    REQUIRE( hit );
    CHECK( hit->normal.y > 0.0f );

    // 山の陰: 手前の山に当たり、奥の地面には届かない
    field.modify( { 100, 100, 110, 110 }, []( u32, u32, float& h ) { h = 500.0f; } );
    tree.update( field, field.take_changes().tiles );
    hit = terrain::raycast( field, tree, { 150.0f, 300.0f, 210.0f }, { 1.0f, 0.0f, 0.0f } );
    REQUIRE( hit );
    CHECK( hit->position.x > 190.0f );
    CHECK( hit->position.x < 202.0f );
}

TEST_CASE( "terrain::apply_brush・level_area: 盛る・掘る・平らにする・ならす、敷地をならして縁をなじませる" )
{
    terrain::height_field field( { .cells_x = 64, .cells_z = 64, .spacing = 2.0f } );
    (void)field.take_changes();
    const glm::vec3 center( 64.0f, 0.0f, 64.0f );

    // 重み: 中は 1、縁で 0
    const terrain::brush b{ .center = center, .radius = 20.0f, .falloff = 0.5f, .strength = 10.0f, .mode = terrain::brush_mode::raise };
    CHECK( terrain::brush_weight( b, 0.0f ) == 1.0f );
    CHECK( terrain::brush_weight( b, 10.0f ) == 1.0f );
    CHECK( terrain::brush_weight( b, 15.0f ) == doctest::Approx( 0.5f ) );
    CHECK( terrain::brush_weight( b, 20.0f ) == 0.0f );

    const terrain::sample_rect rect = terrain::apply_brush( field, b, 0.5f );
    CHECK_FALSE( rect.empty() );
    CHECK( field.sample( 32, 32 ) == doctest::Approx( 5.0f ) );
    CHECK( field.sample( 32 + 8, 32 ) > 0.0f );    // 縁の近く(16 m)は盛られるが……
    CHECK( field.sample( 32 + 8, 32 ) < 5.0f );    // ……中より低い
    CHECK( field.sample( 32 + 10, 32 ) == 0.0f );  // 20 m(縁)は 0
    CHECK( field.sample( 0, 0 ) == 0.0f );
    CHECK_FALSE( field.take_changes().tiles.empty() );

    terrain::apply_brush( field, { .center = center, .radius = 20.0f, .strength = 10.0f, .mode = terrain::brush_mode::lower }, 1.0f );
    CHECK( field.sample( 32, 32 ) == doctest::Approx( -5.0f ) );

    terrain::apply_brush( field, { .center = center, .radius = 20.0f, .strength = 100.0f, .mode = terrain::brush_mode::flatten, .target_height = 3.0f }, 1.0f );
    CHECK( field.sample( 32, 32 ) == doctest::Approx( 3.0f ) );

    // mask が 0 の所(x < 64 m)は変えない
    const float kept = field.sample( 30, 32 );
    terrain::apply_brush( field,
                          { .center = center, .radius = 20.0f, .strength = 4.0f, .mode = terrain::brush_mode::raise,
                            .mask = []( glm::vec2 p ) { return p.x < 64.0f ? 0.0f : 1.0f; } },
                          1.0f );
    CHECK( field.sample( 30, 32 ) == kept );
    CHECK( field.sample( 32, 32 ) == doctest::Approx( 7.0f ) );   // 64 m は守らない側

    // ならす: とがった 1 点が周りに近づく
    field.set( 10, 10, 90.0f );
    terrain::apply_brush( field, { .center = { 20.0f, 0.0f, 20.0f }, .radius = 6.0f, .falloff = 0.0f, .strength = 100.0f, .mode = terrain::brush_mode::smooth }, 1.0f );
    CHECK( field.sample( 10, 10 ) == doctest::Approx( 10.0f ) );   // 9 点の平均
    CHECK( field.sample( 11, 10 ) == doctest::Approx( 10.0f ) );

    // 敷地: 中は決めた高さ、blend の外は元のまま、間はその間
    terrain::height_field slope = sloped_field( 64 );
    terrain::level_area( slope, { 40.0f, 40.0f }, { 60.0f, 56.0f }, 20.0f, 8.0f );
    CHECK( slope.sample( 25, 24 ) == doctest::Approx( 20.0f ) );
    CHECK( slope.sample( 30, 24 ) == doctest::Approx( 20.0f ) );
    CHECK( slope.sample( 40, 24 ) == doctest::Approx( 40.0f * 0.5f + 24.0f * 0.25f ) );   // 20 m 外
    const float between = slope.sample( 32, 24 );   // 4 m 外
    CHECK( between != doctest::Approx( 20.0f ) );
    CHECK( between != doctest::Approx( 32.0f * 0.5f + 24.0f * 0.25f ) );
}

TEST_CASE( "scene::screen_ray: 画面の真ん中は前、右上の角は画角の端" )
{
    scene::camera lens;
    lens.vertical_fov = glm::radians( 90.0f );
    scene::transform t;
    t.position = { 1.0f, 2.0f, 3.0f };
    const scene::camera_ray center = scene::screen_ray( lens, t, { 100.0f, 50.0f }, { 200.0f, 100.0f } );
    CHECK( center.origin == t.position );
    CHECK( center.direction.z == doctest::Approx( -1.0f ) );
    // 右上の角: 縦は tan 45° = 1、横は縦横比 2 倍
    const scene::camera_ray corner = scene::screen_ray( lens, t, { 200.0f, 0.0f }, { 200.0f, 100.0f } );
    const glm::vec3 expected = glm::normalize( glm::vec3( 2.0f, 1.0f, -1.0f ) );
    CHECK( corner.direction.x == doctest::Approx( expected.x ) );
    CHECK( corner.direction.y == doctest::Approx( expected.y ) );
    CHECK( corner.direction.z == doctest::Approx( expected.z ) );
    // 向きを回す(Y 軸まわりに 90°: 前は -X)
    t.rotation = glm::angleAxis( glm::radians( 90.0f ), glm::vec3( 0.0f, 1.0f, 0.0f ) );
    CHECK( scene::screen_ray( lens, t, { 100.0f, 50.0f }, { 200.0f, 100.0f } ).direction.x == doctest::Approx( -1.0f ) );
}

TEST_CASE( "rg_blackboard: CPU の値のスロット" )
{
    std::unique_ptr<rhi::device> device = test::create_fake_device();
    rg_resource_pool pool{ *device };
    render_graph graph{ *device, pool };
    rg_blackboard blackboard( graph );
    constexpr rg_value_slot<int> number{ .name = "number" };
    constexpr rg_value_slot<float> same_name{ .name = "number" };
    CHECK( blackboard.find( number ) == nullptr );
    blackboard.set( number, 7 );
    REQUIRE( blackboard.find( number ) );
    CHECK( *blackboard.find( number ) == 7 );
    CHECK( blackboard.find( same_name ) == nullptr );   // 型が違う
    blackboard.set( number, 9 );
    CHECK( *blackboard.find( number ) == 9 );
    blackboard.reset();
    CHECK( blackboard.find( number ) == nullptr );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.terrain・ne.terrain_shadows: GBuffer とカスケードに描き足す。地形が無ければ何もしない" )
{
    terrain::register_features( registry );
    const auto pipeline = create_pipeline( R"(
prepare      scene_upload    ne.scene_upload
opaque       opaque          ne.gbuffer
opaque       terrain         ne.terrain
after_opaque shadows         ne.directional_shadows
after_opaque terrain_shadows ne.terrain_shadows
lighting     lighting        ne.lighting
output       tonemap         ne.tonemap
output       output          ne.output
)" );
    const std::string patch_draw = std::format( "draw {}", terrain::patch_quads * terrain::patch_quads * 6 );
    const auto terrain_draws = [ & ] {
        return std::ranges::count_if( fake.log, [ & ]( const std::string& line ) { return line.starts_with( patch_draw ); } );
    };

    // 地形が無い
    render( *pipeline );
    CHECK( terrain_draws() == 0 );

    terrain::height_field field = sloped_field( 512 );   // 1 km 四方
    auto tree = std::make_shared<terrain::lod_tree>();
    tree->rebuild( field );
    terrain::gpu_terrain terrain_gpu( *device );
    terrain_gpu.reset( field.desc(), field.heights(), field.surface(), tree );
    REQUIRE_FALSE( terrain_gpu.empty() );

    // ビューに入れるため、fixture の render() の前に view_recorder の代わりに機能で入れる
    std::shared_ptr<const terrain::terrain_material> shared_material;
    terrain::terrain_overlay overlay;
    terrain::grass_look grass;
    struct terrain_parameter_with_material final : render_feature
    {
        terrain::terrain_view source;
        const std::shared_ptr<const terrain::terrain_material>* material = nullptr;
        const terrain::terrain_overlay* overlay = nullptr;
        const terrain::grass_look* grass = nullptr;
        void prepare_view( render_view& view ) override
        {
            terrain::terrain_view v = source;
            v.material = *material;
            v.overlay = *overlay;
            v.grass = *grass;
            view.parameters.set( v );
        }
        void build( render_graph&, rg_blackboard&, const render_view& ) override {}
    };
    registry.add( "test.terrain_view", [ & ]( const feature_context& ) -> result<std::unique_ptr<render_feature>> {
        auto feature = std::make_unique<terrain_parameter_with_material>();
        feature->source = { .terrain = &terrain_gpu };
        feature->material = &shared_material;
        feature->overlay = &overlay;
        feature->grass = &grass;
        return std::unique_ptr<render_feature>( std::move( feature ) );
    } );
    const auto with_terrain = create_pipeline( R"(
prepare      terrain_view    test.terrain_view
prepare      scene_upload    ne.scene_upload
opaque       opaque          ne.gbuffer
opaque       terrain         ne.terrain
opaque       grass           ne.terrain_grass
after_opaque shadows         ne.directional_shadows
after_opaque terrain_shadows ne.terrain_shadows
lighting     lighting        ne.lighting
after_lighting water         ne.terrain_water
output       tonemap         ne.tonemap
output       output          ne.output
)" );
    render( *with_terrain, glm::vec3( 500.0f, 300.0f, 900.0f ) );
    INFO( fake.dump() );
    // GBuffer に 1 回、カスケードごとに 1 回(4 つ)。水が無いので水面は描かない
    CHECK( terrain_draws() == 5 );

    // 草: 生やさない設定なら描かない。生やすと輪ごとに 1 回(株の葉の数 × 葉 1 枚の頂点 × 格子の点)。外の輪ほど間隔が 2 倍で、格子は間隔の倍数にそろう
    const std::string blade_draw = std::format( "draw {} ", shader::terrain_grass_blade_vertices );
    const auto grass_draws = [ & ] {
        return std::ranges::count_if( fake.log, [ & ]( const std::string& line ) { return line.starts_with( blade_draw ); } );
    };
    CHECK( grass_draws() == 0 );
    grass = { .enabled = true, .spacing = 0.5f, .radius = 10.0f, .rings = 3 };
    render( *with_terrain, glm::vec3( 500.0f, 300.0f, 900.0f ) );
    CHECK( grass_draws() == 3 );
    CHECK( terrain_draws() == 5 );
    bool found_ring = false;
    for( const auto& [ name, bytes ] : fake.last_constant_buffers )
    {
        if( bytes.size() == sizeof( shader::terrain_grass_frame ) )
        {
            shader::terrain_grass_frame ring{};
            std::memcpy( &ring, bytes.data(), sizeof( ring ) );
            found_ring = ring.spacing == doctest::Approx( 2.0f ) && ring.outer_radius == doctest::Approx( 40.0f ) &&
                         ring.inner_radius == doctest::Approx( 20.0f ) && ring.max_radius == doctest::Approx( 40.0f ) &&
                         std::fmod( ring.grid_origin.x, ring.spacing ) == doctest::Approx( 0.0f ).epsilon( 1e-4 ) &&
                         ring.grid_origin.x <= ring.center.x - ring.outer_radius &&
                         ring.grid_origin.x + float( ring.grid_count - 1 ) * ring.spacing >= ring.center.x + ring.outer_radius &&
                         ring.center.x == doctest::Approx( 500.0f ) && ring.center.y == doctest::Approx( 900.0f );
        }
    }
    CHECK( found_ring );

    // 株: 葉の数は輪 2 つで半分(1 まで)。描く頂点の数は葉の数 × 葉 1 枚の頂点
    grass.blades = 8;
    grass.ground = 0.7f;
    render( *with_terrain, glm::vec3( 500.0f, 300.0f, 900.0f ) );
    for( const u32 blades : { 8u, 6u, 4u } )
    {
        const std::string draw = std::format( "draw {} ", shader::terrain_grass_blade_vertices * blades );
        CHECK( std::ranges::count_if( fake.log, [ & ]( const std::string& line ) { return line.starts_with( draw ); } ) == 1 );
    }
    // 地形の描くパスも草の見た目を受け取る(草の生える所の地面を草の色にする)
    bool terrain_grass = false;
    for( const auto& [ name, bytes ] : fake.last_constant_buffers )
    {
        if( bytes.size() == sizeof( shader::terrain_frame ) )
        {
            shader::terrain_frame frame{};
            std::memcpy( &frame, bytes.data(), sizeof( frame ) );
            terrain_grass = terrain_grass || ( frame.grass.enabled == 1u && frame.grass.ground == doctest::Approx( 0.7f ) );
        }
    }
    CHECK( terrain_grass );
    // 輪の外の端で次の輪の草の量まで間引く(一番外は間引かない)
    std::vector<float> keep_ends;
    for( const auto& [ name, bytes ] : fake.last_constant_buffers )
    {
        if( bytes.size() == sizeof( shader::terrain_grass_frame ) )
        {
            shader::terrain_grass_frame ring{};
            std::memcpy( &ring, bytes.data(), sizeof( ring ) );
            keep_ends.push_back( ring.keep_end );
        }
    }
    REQUIRE_FALSE( keep_ends.empty() );
    CHECK( keep_ends.back() == 1.0f );   // 最後に描いた輪(一番外)
    grass.enabled = false;

    // 一部を書き換えると、次のフレームの最初に転送する
    field.modify( { 10, 10, 20, 20 }, []( u32, u32, float& h ) { h = 50.0f; } );
    const terrain::height_field_changes changes = field.take_changes();
    std::vector<terrain::height_patch> patches;
    for( const u32 tile : changes.tiles )
    {
        patches.push_back( terrain::copy_patch( field, field.tile_samples( tile ) ) );
    }
    tree->update( field, changes.tiles );
    terrain_gpu.update( std::move( patches ), tree );
    CHECK( terrain_gpu.pending_patches() == 1 );
    render( *with_terrain, glm::vec3( 500.0f, 300.0f, 900.0f ) );
    CHECK( terrain_gpu.pending_patches() == 0 );
    // GPU の高さのバッファが書き換わった
    bool updated = false;
    for( const auto& [ handle, buffer ] : fake.buffers )
    {
        if( buffer.name == "ne.terrain.heights" )
        {
            glm::vec2 h( 0.0f );   // 地面、水面
            std::memcpy( &h, buffer.data.data() + ( 15 * field.samples_x() + 15 ) * sizeof( glm::vec2 ), sizeof( h ) );
            updated = h.x == 50.0f && h.y == 50.0f - field.desc().shore.max_depth;   // 水から遠い描く水面は地面の下
        }
    }
    CHECK( updated );

    // マスの塗り: 全部を送り、書き換えた行だけを後で送る
    terrain::cell_paint paint( { .cells_x = 10, .cells_z = 6, .cell_size = 8.0f } );
    paint.set( 3, 2, 2 );
    (void)paint.take_changes();
    terrain_gpu.reset_cells( paint.desc(), paint.values() );
    CHECK_FALSE( terrain_gpu.has_cells() );   // マスの格子が無い
    terrain_gpu.set_cell_grid( paint.desc() );
    CHECK( terrain_gpu.has_cells() );
    paint.set( 5, 4, 1 );
    const terrain::cell_paint_changes cell_changes = paint.take_changes();
    REQUIRE( cell_changes.rows == std::vector<u32>{ 4 } );
    terrain_gpu.update_cells( terrain::copy_cell_rows( paint, cell_changes.rows ) );
    CHECK( terrain_gpu.pending_cell_rows() == 1 );
    render( *with_terrain, glm::vec3( 500.0f, 300.0f, 900.0f ) );
    CHECK( terrain_gpu.pending_cell_rows() == 0 );
    bool painted = false;
    for( const auto& [ handle, buffer ] : fake.buffers )
    {
        if( buffer.name == "ne.terrain.cells" )
        {
            painted = buffer.data.size() == 12u * 6u && buffer.data[ 2 * 12 + 3 ] == std::byte{ 2 } && buffer.data[ 4 * 12 + 5 ] == std::byte{ 1 };
        }
    }
    CHECK( painted );

    // 覆い: マスの格子と同じ格子のときだけ使う。書き換えた行だけを後で送る
    terrain::cell_paint cover( { .cells_x = 10, .cells_z = 6, .cell_size = 4.0f } );
    terrain_gpu.reset_cover( 0, cover.desc(), cover.values() );
    CHECK_FALSE( terrain_gpu.has_cover( 0 ) );   // 格子が違う
    cover = terrain::cell_paint( paint.desc() );
    cover.set( 1, 1, 200 );
    (void)cover.take_changes();
    terrain_gpu.reset_cover( 0, cover.desc(), cover.values() );
    CHECK( terrain_gpu.has_cover( 0 ) );
    CHECK_FALSE( terrain_gpu.has_cover( 1 ) );
    CHECK_FALSE( terrain_gpu.has_cover( 7 ) );   // 範囲の外
    cover.set( 2, 3, 255 );
    terrain_gpu.update_cover( 0, terrain::copy_cell_rows( cover, cover.take_changes().rows ) );
    CHECK( terrain_gpu.pending_cover_rows( 0 ) == 1 );
    grass = { .enabled = true, .spacing = 0.5f, .radius = 10.0f, .rings = 1, .cover_density = 0.25f, .cover_patch_size = 3.0f, .cover1_bare = 1.5f };
    render( *with_terrain, glm::vec3( 500.0f, 300.0f, 900.0f ) );
    CHECK( terrain_gpu.pending_cover_rows( 0 ) == 0 );
    bool covered = false;
    for( const auto& [ handle, buffer ] : fake.buffers )
    {
        if( buffer.name == "ne.terrain.cover0" )
        {
            covered = buffer.data[ 1 * 12 + 1 ] == std::byte{ 200 } && buffer.data[ 3 * 12 + 2 ] == std::byte{ 255 };
        }
    }
    CHECK( covered );
    bool grass_cover = false;
    for( const auto& [ name, bytes ] : fake.last_constant_buffers )
    {
        if( bytes.size() == sizeof( shader::terrain_grass_frame ) )
        {
            shader::terrain_grass_frame ring{};
            std::memcpy( &ring, bytes.data(), sizeof( ring ) );
            grass_cover = ring.terrain.grass.cover_density == doctest::Approx( 0.25f ) && ring.terrain.grass.cover_patch_size == doctest::Approx( 3.0f ) &&
                          ring.terrain.grass.cover1_bare == 1.0f;   // 0〜1 に収める
        }
    }
    CHECK( grass_cover );
    grass.enabled = false;

    // 水を入れると水面を 1 回描く(コピーを作ってから)
    field.modify_water( { 0, 0, 100, 100 }, []( u32, u32, float& w ) { w = 30.0f; } );
    terrain_gpu.reset( field.desc(), field.heights(), field.surface(), [ & ] {
        auto t = std::make_shared<terrain::lod_tree>();
        t->rebuild( field );
        return t;
    }() );
    (void)field.take_changes();
    render( *with_terrain, glm::vec3( 500.0f, 300.0f, 900.0f ) );
    CHECK( terrain_draws() == 6 );
    CHECK( fake.count( "dispatch" ) >= 1 );

    // マテリアルのレイヤー(テクスチャが無ければ invalid_index で tint の色)
    terrain::terrain_material material;
    material.layers.push_back( { .tint = glm::vec3( 0.2f, 0.4f, 0.1f ), .tile_size = 4.0f } );
    material.layers.push_back( { .tint = glm::vec3( 0.5f ), .tile_size = 8.0f, .specular = 1.5f, .slope_min = 0.4f, .triplanar = true } );
    material.covers[ 0 ] = { .layer = 1, .occlusion = 0.5f };
    material.covers[ 1 ] = { .layer = 0, .occlusion = 2.0f };
    material.covers[ 0 ].far_amount = 2.0f;
    material.rock.amount = 0.8f;
    material.rock.band_amount = 3.0f;
    shared_material = std::make_shared<const terrain::terrain_material>( std::move( material ) );
    render( *with_terrain, glm::vec3( 500.0f, 300.0f, 900.0f ) );
    CHECK( terrain_draws() == 6 );
    bool found_layers = false;
    for( const auto& [ name, bytes ] : fake.last_constant_buffers )
    {
        if( bytes.size() == sizeof( shader::terrain_frame ) )
        {
            shader::terrain_frame frame{};
            std::memcpy( &frame, bytes.data(), sizeof( frame ) );
            found_layers = frame.layer_count == 2 && frame.layers[ 0 ].albedo == shader::invalid_index &&
                           frame.layers[ 0 ].specular == 0.5f && frame.layers[ 1 ].specular == 1.0f &&   // 既定 0.5、0〜1 に収める
                           frame.layers[ 1 ].flags == shader::terrain_layer_triplanar && frame.layers[ 1 ].inverse_tile == doctest::Approx( 0.125f ) &&
                           frame.cover_layer == 2u && frame.cover1_layer == 1u &&   // 覆いのレイヤーは番号 + 1
                           frame.cover_occlusion == 0.5f && frame.cover1_occlusion == 1.0f;   // 0〜1 に収める
            CHECK( frame.cover_far[ 0 ].amount == 1.0f );   // 遠くの覆いの色: 0〜1 に収める
            CHECK( frame.cover_far[ 1 ].amount == 0.0f );
            CHECK( frame.rock.amount == doctest::Approx( 0.8f ) );   // 急な所の大きな模様
            CHECK( frame.rock.band_amount == 1.0f );
            CHECK( frame.overlay.grid_opacity == 0.0f );   // 見せないものは濃さ 0
            CHECK( frame.overlay.highlight_count == 0u );
        }
    }
    CHECK( found_layers );

    // 重ねて描くもの(グリッドと範囲の強調)は定数に入る。長方形の角は小さい順にそろえる
    overlay = { .grid = { .visible = true, .cell_size = 8.0f, .opacity = 0.4f, .radius = 120.0f },
                .highlights = { { { .visible = false },
                                  { .visible = true, .min = { 24.0f, 16.0f }, .max = { 16.0f, 24.0f } },
                                  { .visible = true, .min = { 0.0f, 0.0f }, .max = { 8.0f, 8.0f }, .color = { 1.0f, 0.0f, 0.0f } } } } };
    render( *with_terrain, glm::vec3( 500.0f, 300.0f, 900.0f ) );
    bool found_overlay = false;
    for( const auto& [ name, bytes ] : fake.last_constant_buffers )
    {
        if( bytes.size() == sizeof( shader::terrain_frame ) )
        {
            shader::terrain_frame frame{};
            std::memcpy( &frame, bytes.data(), sizeof( frame ) );
            found_overlay = frame.overlay.grid_cell == 8.0f && frame.overlay.grid_opacity == doctest::Approx( 0.4f ) &&
                            frame.overlay.grid_radius == 120.0f && frame.overlay.highlight_count == 2u &&   // 見せるものだけを前に詰める
                            frame.overlay.highlights[ 0 ].min == glm::vec2( 16.0f ) && frame.overlay.highlights[ 0 ].max == glm::vec2( 24.0f ) &&
                            frame.overlay.highlights[ 0 ].fill > 0.0f && frame.overlay.highlights[ 1 ].color == glm::vec3( 1.0f, 0.0f, 0.0f );
        }
    }
    CHECK( found_overlay );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.terrain・ne.terrain_water: 遠景の層を、穴と LOD の倍率を入れて本体の地形の後に描く。影には描かない" )
{
    terrain::register_features( registry );
    terrain::height_field field = sloped_field( 256 );   // 512 m 四方
    auto tree = std::make_shared<terrain::lod_tree>();
    tree->rebuild( field );
    terrain::gpu_terrain main_terrain( *device );
    main_terrain.reset( field.desc(), field.heights(), field.surface(), tree );

    // 遠景の層: 16 m 間隔で本体の地形のまわり 1 km。水面のある所(湖)を持つ
    terrain::height_field far_field( { .cells_x = 160, .cells_z = 160, .spacing = 16.0f, .origin = { -1024.0f, -1024.0f } } );
    far_field.modify( far_field.bounds(), []( u32, u32, float& h ) { h = 5.0f; } );
    far_field.modify_water( { 0, 0, 20, 20 }, []( u32, u32, float& w ) { w = 8.0f; } );
    auto far_tree = std::make_shared<terrain::lod_tree>();
    far_tree->rebuild( far_field );
    terrain::gpu_terrain far( *device );
    far.reset( far_field.desc(), far_field.heights(), far_field.surface(), far_tree );
    REQUIRE_FALSE( far.empty() );
    // 森の覆い 0(塗りは無い)
    const terrain::cell_paint_desc forest{ .cells_x = 320, .cells_z = 320, .cell_size = 8.0f, .origin = { -1024.0f, -1024.0f } };
    far.set_cell_grid( forest );   // 塗りは無く、覆い 0 だけ
    far.reset_cover( 0, forest, std::vector<u8>( std::size_t( 320 ) * 320, 200 ) );
    REQUIRE( far.has_cover( 0 ) );
    // 水面の流れの速さ(サンプルごと。数が合わなければ持たない)
    far.reset_flow( std::vector<glm::vec2>( 10, glm::vec2( 1.0f, 0.0f ) ) );
    CHECK_FALSE( far.has_flow() );
    far.reset_flow( std::vector<glm::vec2>( std::size_t( 161 ) * 161, glm::vec2( 1.0f, 0.0f ) ) );
    REQUIRE( far.has_flow() );

    u32 far_count = 0;
    registry.add( "test.terrain_view", [ & ]( const feature_context& ) -> result<std::unique_ptr<render_feature>> {
        struct feature final : render_feature
        {
            terrain::gpu_terrain* main_terrain = nullptr;
            terrain::gpu_terrain* far = nullptr;
            const u32* far_count = nullptr;
            void prepare_view( render_view& view ) override
            {
                terrain::terrain_view v{ .terrain = main_terrain };
                v.far[ 0 ] = { .terrain = far, .hole_min = { 0.0f, 0.0f }, .hole_max = { 512.0f, 512.0f }, .lod_scale = 8.0f };
                v.far_count = *far_count;
                v.skirt_slope = 0.5f;
                view.parameters.set( v );
            }
            void build( render_graph&, rg_blackboard&, const render_view& ) override {}
        };
        auto made = std::make_unique<feature>();
        made->main_terrain = &main_terrain;
        made->far = &far;
        made->far_count = &far_count;
        return std::unique_ptr<render_feature>( std::move( made ) );
    } );
    const auto pipeline = create_pipeline( R"(
prepare      terrain_view    test.terrain_view
prepare      scene_upload    ne.scene_upload
opaque       opaque          ne.gbuffer
opaque       terrain         ne.terrain
after_opaque shadows         ne.directional_shadows
after_opaque terrain_shadows ne.terrain_shadows
lighting     lighting        ne.lighting
after_lighting water         ne.terrain_water
output       tonemap         ne.tonemap
output       output          ne.output
)" );
    const std::string patch_draw = std::format( "draw {}", terrain::patch_quads * terrain::patch_quads * 6 );
    const auto draws = [ & ] { return std::ranges::count_if( fake.log, [ & ]( const std::string& line ) { return line.starts_with( patch_draw ); } ); };
    const glm::vec3 eye( 256.0f, 200.0f, 600.0f );

    render( *pipeline, eye );
    const auto without = draws();   // GBuffer とカスケード。水は無い
    CHECK( without >= 2 );

    far_count = 1;
    render( *pipeline, eye );
    INFO( fake.dump() );
    CHECK( draws() == without + 2 );   // 遠景の地面と水面(影には描かない)

    // 最後に描いたのは遠景の層: 穴・LOD の倍率・スカート、層の格子(16 m)(影のパスの定数は穴なし)
    bool found = false;
    for( const auto& [ name, bytes ] : fake.last_constant_buffers )
    {
        if( bytes.size() == sizeof( shader::terrain_frame ) )
        {
            shader::terrain_frame frame{};
            std::memcpy( &frame, bytes.data(), sizeof( frame ) );
            // 穴の縁と中の頂点は内側の層(本体の地形。2 m、257 サンプル)の高さを読む
            found = found || ( frame.hole == glm::vec4( 0.0f, 0.0f, 512.0f, 512.0f ) && frame.lod_scale == 8.0f && frame.skirt_slope == 0.5f &&
                               frame.water.tiles == shader::invalid_index && frame.inner_heights != shader::invalid_index &&
                               frame.inner_samples_x == 257u && frame.inner_spacing == 2.0f && frame.inner_origin == glm::vec2( 0.0f ) );
        }
        if( bytes.size() == sizeof( shader::terrain_water_frame ) )
        {
            shader::terrain_water_frame water{};
            std::memcpy( &water, bytes.data(), sizeof( water ) );
            CHECK( water.terrain.hole.z == 512.0f );
            CHECK( water.terrain.lod_scale == 8.0f );
            CHECK( water.layer_flow != shader::invalid_index );   // 遠景の層の流れの速さ(瀬の泡)
            CHECK( water.terrain.water.east == shader::invalid_index );    // 水の計算は本体の地形だけ
        }
    }
    CHECK( found );
    bool far_grid = false;
    for( const auto& [ name, values ] : fake.last_constants )
    {
        if( values.size() == sizeof( shader::terrain_draw_constants ) / 4 )
        {
            shader::terrain_draw_constants c{};
            std::memcpy( &c, values.data(), sizeof( c ) );
            far_grid = far_grid || ( c.spacing == 16.0f && c.samples_x == 161u && c.origin.x == -1024.0f && c.cells == shader::invalid_index &&
                                     c.cover != shader::invalid_index && c.cells_x == 320u && c.cell_origin.x == -1024.0f );
        }
    }
    CHECK( far_grid );

    // 高さを入れ替えると流れの速さは消える(水面と組)
    far.reset( far_field.desc(), far_field.heights(), far_field.surface(), far_tree );
    CHECK_FALSE( far.has_flow() );
}

TEST_CASE( "terrain: shape_water は岸の外の水面を地面の下へ沈めながら延ばす" )
{
    // 平らな地面(高さ 0)の 1 列。x = 0〜2 が水の中(水面 1)
    constexpr u32 n = 40;
    std::vector<float> ground( n * 3, 0.0f );
    std::vector<float> water( n * 3, terrain::no_water );
    for( u32 z = 0; z < 3; ++z )
    {
        for( u32 x = 0; x < 3; ++x )
        {
            water[ z * n + x ] = 1.0f;
        }
    }
    const terrain::shore_settings shore{ .range = 16.0f, .min_depth = 0.5f, .max_depth = 4.0f };
    std::vector<float> out( n * 3, 123.0f );
    terrain::shape_water( ground, water, out, n, 3, 2.0f, shore, { 0, 0, n, 3 } );
    CHECK( out[ n + 1 ] == 1.0f );                                  // 水の中はそのまま
    CHECK( out[ n + 3 ] == doctest::Approx( -( 0.5f + 3.5f * 2.0f / 16.0f ) ) );   // 2 m 外: 0.5 + 3.5 × 2 / 16 だけ下
    CHECK( out[ n + 10 ] == doctest::Approx( -( 0.5f + 3.5f * 16.0f / 16.0f ) ) );  // 16 m 外: max_depth 下
    CHECK( out[ n + 30 ] == doctest::Approx( -4.0f ) );               // その先も max_depth 下
    for( u32 x = 4; x < n; ++x )
    {
        CHECK( out[ n + x ] <= out[ n + x - 1 ] );   // 外ほど深い
    }
    // rect の外は書かない
    std::fill( out.begin(), out.end(), 123.0f );
    terrain::shape_water( ground, water, out, n, 3, 2.0f, shore, { 5, 0, 10, 3 } );
    CHECK( out[ n + 4 ] == 123.0f );
    CHECK( out[ n + 10 ] == 123.0f );
    CHECK( out[ n + 5 ] == doctest::Approx( -( 0.5f + 3.5f * 6.0f / 16.0f ) ) );

}

TEST_CASE( "terrain: 水面の層(描く水面、深さ)、木の水のあるノードと水だけを選ぶ" )
{
    terrain::height_field field = sloped_field( 256 );   // h = 0.5 x + 0.25 z(サンプルの番号で)
    const float max_depth = field.desc().shore.max_depth;
    CHECK( field.water_sample( 3, 3 ) == terrain::no_water );
    CHECK_FALSE( field.wet( 3, 3 ) );
    CHECK( field.surface_sample( 3, 3 ) == doctest::Approx( field.sample( 3, 3 ) - max_depth ) );
    CHECK( field.water_depth_at( { 10.0f, 10.0f } ) == 0.0f );
    // 左下の角(タイル 0)だけに池(水面 12。地面がそれより低い所が水の中)
    field.modify_water( { 0, 0, 20, 20 }, []( u32, u32, float& w ) { w = 12.0f; } );
    CHECK( field.wet( 5, 5 ) );
    CHECK_FALSE( field.wet( 19, 19 ) );   // 地面 14.25 > 12
    CHECK( field.water_at( { 10.0f, 10.0f } ) == doctest::Approx( 12.0f ) );
    CHECK( field.water_depth_at( { 2.0f, 2.0f } ) == doctest::Approx( 12.0f - field.height_at( { 2.0f, 2.0f } ) ) );
    // 岸の外の描く水面は地面の下で、遠くは max_depth 下
    CHECK( field.surface_sample( 20, 5 ) < field.sample( 20, 5 ) - 0.4f );
    CHECK( field.surface_sample( 20, 5 ) > field.sample( 20, 5 ) - max_depth );
    CHECK( field.surface_sample( 100, 100 ) == doctest::Approx( field.sample( 100, 100 ) - max_depth ) );
    CHECK( field.water_depth_at( { 60.0f, 10.0f } ) == 0.0f );
    // 水面を書いた所の周り(range)の描く水面も変わるので、隣のタイルも記録される
    (void)field.take_changes();
    field.modify_water( { 30, 0, 31, 1 }, []( u32, u32, float& w ) { w = 100.0f; } );   // タイル 0 の端
    const auto changes = field.take_changes();
    CHECK( std::ranges::find( changes.tiles, 1u ) != changes.tiles.end() );
    CHECK_FALSE( field.wet( 34, 0 ) );

    terrain::lod_tree tree;
    tree.rebuild( field );
    CHECK( tree.has_water( 0, 0, 0 ) );
    CHECK_FALSE( tree.has_water( 0, 1, 0 ) );
    CHECK( tree.has_water( tree.level_count() - 1, 0, 0 ) );
    std::vector<terrain::lod_node> nodes;
    tree.select( { .lod_position = { 500.0f, 50.0f, 500.0f }, .frustum = everything(), .settings = {}, .water = true }, nodes );
    REQUIRE( !nodes.empty() );
    for( const terrain::lod_node& node : nodes )
    {
        CHECK( node.origin.x < 64.0f );   // 池を含むノードだけ
        CHECK( node.origin.y < 64.0f );
    }
    // 地面より低い水面は水ではない
    field.modify_water( field.bounds(), []( u32, u32, float& w ) { w = -5.0f; } );
    tree.rebuild( field );
    CHECK_FALSE( tree.has_water( tree.level_count() - 1, 0, 0 ) );
    // 地面を掘って水面より低くすると水の中になる(書いた水面は残る)
    field.modify_water( { 0, 0, 20, 20 }, []( u32, u32, float& w ) { w = 12.0f; } );
    field.modify( { 30, 30, 32, 32 }, []( u32, u32, float& h ) { h = 0.0f; } );
    CHECK_FALSE( field.wet( 30, 30 ) );   // そこには水面を書いていない
    CHECK( field.surface_sample( 30, 30 ) < 0.0f );
}

TEST_CASE( "terrain::cell_paint: マスの値と、変わった行の記録(行は 4 バイトの倍数)" )
{
    terrain::cell_paint paint( { .cells_x = 5, .cells_z = 3, .cell_size = 8.0f, .origin = { 10.0f, 20.0f } } );
    CHECK( paint.row_pitch() == 8u );
    CHECK( paint.values().size() == 24u );
    CHECK( paint.take_changes().reset );   // 作ったときは全部
    CHECK( paint.take_changes().empty() );
    paint.set( 4, 2, 7 );
    paint.set( 0, 0, 1 );
    paint.set( 0, 0, 1 );                  // 同じ値は記録しない
    paint.set( 5, 0, 1 );                  // 範囲の外は何もしない
    CHECK( paint.get( 4, 2 ) == 7 );
    CHECK( paint.get( 5, 0 ) == 0 );
    CHECK( paint.values()[ 2 * 8 + 4 ] == 7 );
    const terrain::cell_paint_changes changes = paint.take_changes();
    CHECK_FALSE( changes.reset );
    CHECK( changes.rows == std::vector<u32>{ 0, 2 } );
    CHECK( paint.take_changes().empty() );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.terrain_canopy: 森の密度の覆いがあれば ambient_occlusion に樹冠の遮りを掛ける。地形か覆いが無ければ何もしない" )
{
    terrain::register_features( registry );
    terrain::height_field field = sloped_field( 512 );
    auto tree = std::make_shared<terrain::lod_tree>();
    tree->rebuild( field );
    terrain::gpu_terrain terrain_gpu( *device );
    terrain_gpu.reset( field.desc(), field.heights(), field.surface(), tree );
    bool with_view = false;
    struct canopy_terrain_view final : render_feature
    {
        terrain::gpu_terrain* terrain = nullptr;
        const bool* enabled = nullptr;
        void prepare_view( render_view& view ) override
        {
            if( *enabled )
            {
                view.parameters.set( terrain::terrain_view{ .terrain = terrain } );
            }
        }
        void build( render_graph&, rg_blackboard&, const render_view& ) override {}
    };
    registry.add( "test.canopy_view", [ & ]( const feature_context& ) -> result<std::unique_ptr<render_feature>> {
        auto feature = std::make_unique<canopy_terrain_view>();
        feature->terrain = &terrain_gpu;
        feature->enabled = &with_view;
        return std::unique_ptr<render_feature>( std::move( feature ) );
    } );
    const auto pipeline = create_pipeline( R"(
prepare      terrain_view    test.canopy_view
prepare      scene_upload    ne.scene_upload
opaque       opaque          ne.gbuffer
opaque       terrain         ne.terrain
after_opaque gtao            ne.gtao
after_opaque canopy          ne.terrain_canopy strength=0.6 density=0.3 depth=8 height=18 fade_start=100 fade_end=400
lighting     lighting        ne.lighting
output       tonemap         ne.tonemap
output       output          ne.output
)" );
    const auto canopy_frame = [ & ]() -> std::optional<shader::terrain_canopy_frame> {
        for( const auto& [ name, bytes ] : fake.last_constant_buffers )
        {
            if( bytes.size() == sizeof( shader::terrain_canopy_frame ) )
            {
                shader::terrain_canopy_frame frame{};
                std::memcpy( &frame, bytes.data(), sizeof( frame ) );
                return frame;
            }
        }
        return std::nullopt;
    };

    // 地形が無い
    render( *pipeline, glm::vec3( 500.0f, 300.0f, 900.0f ) );
    CHECK_FALSE( canopy_frame() );

    // 地形はあるが覆いが無い
    with_view = true;
    fake.last_constant_buffers.clear();
    render( *pipeline, glm::vec3( 500.0f, 300.0f, 900.0f ) );
    CHECK_FALSE( canopy_frame() );

    // 覆い(マスの格子と同じ格子)があれば遮る
    terrain::cell_paint paint( { .cells_x = 64, .cells_z = 64, .cell_size = 16.0f } );
    terrain_gpu.set_cell_grid( paint.desc() );
    terrain_gpu.reset_cells( paint.desc(), paint.values() );
    terrain::cell_paint cover( paint.desc() );
    cover.set( 30, 50, 255 );
    terrain_gpu.reset_cover( 0, cover.desc(), cover.values() );
    REQUIRE( terrain_gpu.has_cover( 0 ) );
    fake.last_constant_buffers.clear();
    render( *pipeline, glm::vec3( 500.0f, 300.0f, 900.0f ) );
    INFO( fake.dump() );
    const std::optional<shader::terrain_canopy_frame> frame = canopy_frame();
    REQUIRE( frame );
    CHECK( frame->strength == doctest::Approx( 0.6f ) );
    CHECK( frame->density == doctest::Approx( 0.3f ) );
    CHECK( frame->depth == doctest::Approx( 8.0f ) );
    CHECK( frame->canopy_height == doctest::Approx( 18.0f ) );
    CHECK( frame->fade_start == doctest::Approx( 100.0f ) );
    CHECK( frame->fade_end == doctest::Approx( 400.0f ) );
    CHECK( frame->canopy_unit == doctest::Approx( terrain::canopy_unit ) );
    CHECK( frame->cell_size == doctest::Approx( 16.0f ) );
    CHECK( frame->spacing == doctest::Approx( field.desc().spacing ) );
    const auto canopy_index = [ & ]() {
        const auto found = fake.last_constants.find( "ne.terrain_canopy.cs" );
        REQUIRE( found != fake.last_constants.end() );
        return found->second[ offsetof( shader::terrain_canopy_constants, canopy ) / sizeof( u32 ) ];
    };
    CHECK( canopy_index() == shader::invalid_index );   // 樹冠の高さが無ければ height で一定

    // 樹冠の高さはマスの格子と同じ格子のときだけ読む
    terrain::cell_paint other( { .cells_x = 32, .cells_z = 32, .cell_size = 16.0f } );
    terrain_gpu.reset_canopy( other.desc(), other.values() );
    CHECK_FALSE( terrain_gpu.has_canopy() );
    terrain::cell_paint canopy( paint.desc() );
    canopy.set( 30, 50, 96 );   // 24 m
    terrain_gpu.reset_canopy( canopy.desc(), canopy.values() );
    REQUIRE( terrain_gpu.has_canopy() );
    fake.last_constants.clear();
    render( *pipeline, glm::vec3( 500.0f, 300.0f, 900.0f ) );
    CHECK( canopy_index() != shader::invalid_index );
    terrain_gpu.clear();
    CHECK_FALSE( terrain_gpu.has_canopy() );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.terrain_water_simulation: 水の計算を 1 フレームに 1 回進め、地形・水面・草のパスに計算のバッファを渡す。地形の書き換えを先に送ってその周りを起こす" )
{
    terrain::register_features( registry );
    terrain::height_field field = sloped_field( 128 );   // 4 × 4 タイル(サンプル 129)
    auto tree = std::make_shared<terrain::lod_tree>();
    tree->rebuild( field );
    terrain::gpu_terrain terrain_gpu( *device );
    terrain_gpu.reset( field.desc(), field.heights(), field.surface(), tree );
    terrain::gpu_shallow_water water( *device, field.samples_x(), field.samples_z(), field.spacing() );
    const terrain::water_source source{ .x = 10, .z = 10, .flow = 1.0f };
    water.set_sources( std::span( &source, 1 ) );
    terrain::water_simulation_frame simulation{ .system = &water, .frame = 1, .seconds = 0.5f };   // 1 ステップ(浅いので max_step)

    struct set_view final : render_feature
    {
        terrain::terrain_view source;
        const terrain::water_simulation_frame* simulation = nullptr;
        void prepare_view( render_view& view ) override
        {
            terrain::terrain_view v = source;
            v.simulation = *simulation;
            view.parameters.set( v );
        }
        void build( render_graph&, rg_blackboard&, const render_view& ) override {}
    };
    registry.add( "test.terrain_view", [ & ]( const feature_context& ) -> result<std::unique_ptr<render_feature>> {
        auto feature = std::make_unique<set_view>();
        feature->source = { .terrain = &terrain_gpu };
        feature->simulation = &simulation;
        return std::unique_ptr<render_feature>( std::move( feature ) );
    } );
    const auto pipeline = create_pipeline( R"(
prepare      terrain_view     test.terrain_view
prepare      water_simulation ne.terrain_water_simulation
prepare      scene_upload     ne.scene_upload
opaque       opaque           ne.gbuffer
opaque       terrain          ne.terrain
lighting     lighting         ne.lighting
after_lighting water          ne.terrain_water
output       tonemap          ne.tonemap
output       output           ne.output
)" );
    REQUIRE( pipeline );
    const auto dispatches_of = [ & ]( std::string_view line ) { return std::ranges::count( fake.log, std::string( line ) ); };

    render( *pipeline );
    INFO( fake.dump() );
    CHECK( water.statistics().steps == 1u );
    CHECK( dispatches_of( "dispatch 4 1 1" ) == 7 );   // reset と 5 つの段と滝の面を探す段(湧く所のタイル 0 と周り 3 つ)
    CHECK( fake.errors.empty() );
    // 地形の GBuffer(水辺の色)も計算の水を読む
    const auto gbuffer_frame = fake.last_constant_buffers.find( "ne.terrain" );
    REQUIRE( gbuffer_frame != fake.last_constant_buffers.end() );
    shader::terrain_frame ground_frame{};
    std::memcpy( &ground_frame, gbuffer_frame->second.data(), sizeof( ground_frame ) );
    CHECK( ground_frame.water.tiles != shader::invalid_index );
    CHECK( ground_frame.water.shore_max_depth == field.desc().shore.max_depth );
    // 水面: 地形の水が無くても、計算の持つタイルのノードを描き、流れのバッファを読む
    const auto water_frame = fake.last_constant_buffers.find( "ne.terrain_water" );
    REQUIRE( water_frame != fake.last_constant_buffers.end() );
    shader::terrain_water_frame bound{};
    std::memcpy( &bound, water_frame->second.data(), sizeof( bound ) );
    CHECK( bound.terrain.water.tiles != shader::invalid_index );
    CHECK( bound.terrain.water.tiles_x == 5u );
    CHECK( bound.terrain.water.east != shader::invalid_index );
    CHECK( bound.terrain.water.thin_flow > 0.0f );
    CHECK( bound.foam_power_end > bound.foam_power_start );
    CHECK( bound.foam_manning > 0.0f );

    // 同じフレームの番号なら進めない
    fake.log.clear();
    render( *pipeline );
    CHECK( dispatches_of( "dispatch 4 1 1" ) == 0 );

    // 地形を書き換えると先に送り、その周りを起こす(眠らせてから)
    for( u64 frame = 2; frame < 40 && water.tiles().awake_count() > 0; ++frame )
    {
        simulation.frame = frame;
        render( *pipeline );
    }
    REQUIRE( water.tiles().awake_count() == 0u );   // 偽の GPU は水深を変えない
    field.modify( { 5, 5, 8, 8 }, []( u32, u32, float& h ) { h += 1.0f; } );
    terrain_gpu.update( { terrain::copy_patch( field, { 5, 5, 8, 8 } ) }, tree );
    simulation.frame = 100;
    fake.log.clear();
    render( *pipeline );
    CHECK( fake.find_prefix( "update " ) != std::string::npos );
    CHECK( water.tiles().awake_count() > 0u );
    CHECK( fake.errors.empty() );
}
