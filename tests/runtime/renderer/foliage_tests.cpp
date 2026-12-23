// 植物(ne/terrain/foliage.h): 塊ごとの書き換えの記録、GPU の形、ne.foliage・ne.foliage_shadows のカリングと間接描画

#include "renderer_fixture.h"

#include "ne/core/math.h"
#include "ne/render/shadow_cascades.h"
#include "ne/terrain/foliage.h"
#include "ne/terrain/render_features.h"

#include "interop/foliage.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>
#include <random>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

TEST_CASE( "terrain::foliage_set: 塊ごとの書き換えを記録し、全部の入れ替えは 1 つにまとめる" )
{
    terrain::foliage_set set;
    CHECK( set.empty() );
    std::vector<terrain::foliage_instance> trees( 10 );
    for( u32 i = 0; i < trees.size(); ++i )
    {
        trees[ i ].position = glm::vec3( float( i ), 0.0f, 0.0f );
    }
    set.assign( trees, { 0, 4, 4, 10 } );   // 空の塊もある
    CHECK( set.chunk_count() == 3 );
    CHECK( set.chunk( 0 ).size() == 4 );
    CHECK( set.chunk( 1 ).empty() );
    CHECK( set.chunk( 2 ).size() == 6 );
    CHECK( set.chunk_first( 2 ) == 4 );

    set.modify_chunk( 2, []( std::span<terrain::foliage_instance> c ) { c[ 0 ].scale = 0.0f; } );
    terrain::foliage_changes changes = set.take_changes();
    CHECK( changes.reset );   // 入れ替えの後の書き換えは入れ替えに含まれる
    CHECK( changes.chunks.empty() );
    CHECK( set.instances()[ 4 ].scale == 0.0f );

    set.modify_chunk( 2, []( std::span<terrain::foliage_instance> c ) { c[ 1 ].scale = 2.0f; } );
    set.modify_chunk( 0, []( std::span<terrain::foliage_instance> ) {} );
    set.modify_chunk( 2, []( std::span<terrain::foliage_instance> ) {} );
    set.modify_chunk( 7, []( std::span<terrain::foliage_instance> ) { FAIL( "範囲の外の塊は呼ばない" ); } );
    changes = set.take_changes();
    CHECK_FALSE( changes.reset );
    CHECK( changes.chunks == std::vector<u32>{ 0, 2 } );
    CHECK( set.take_changes().chunks.empty() );

    // 先頭と最後の無い塊の並びも直す
    set.assign( trees, { 5 } );
    CHECK( set.chunk_count() == 2 );
    CHECK( set.chunk( 1 ).size() == 5 );
}

TEST_CASE( "terrain::pack_foliage: 向き 16 ビット・倍率 1/32・種類 8 ビット" )
{
    const terrain::gpu_foliage_instance a = terrain::pack_foliage( { .position = glm::vec3( 1, 2, 3 ), .yaw = std::numbers::pi_v<float>, .scale = 1.5f, .kind = 3 } );
    CHECK( a.position == glm::vec3( 1, 2, 3 ) );
    CHECK( ( a.packed & 0xFFFFu ) == 32768u );
    CHECK( ( ( a.packed >> 16 ) & 0xFFu ) == 48u );
    CHECK( ( a.packed >> 24 ) == 3u );
    // 負の向きは 1 周足す、倍率は 255 まで
    const terrain::gpu_foliage_instance b = terrain::pack_foliage( { .yaw = -std::numbers::pi_v<float> * 0.5f, .scale = 100.0f, .kind = 300 } );
    CHECK( ( b.packed & 0xFFFFu ) == 49152u );
    CHECK( ( ( b.packed >> 16 ) & 0xFFu ) == 255u );
    CHECK( ( b.packed >> 24 ) == 255u );
}

TEST_CASE( "shader::foliage_wind: 揺れは reach() の中に収まり、reach() は大きすぎない" )
{
    namespace wind = shader::foliage_wind;
    std::mt19937 random( 3 );
    std::uniform_real_distribution<float> unit( 0.0f, 1.0f );
    bool inside = true;
    float most = 0.0f;   // 揺れ ÷ reach()
    for( int i = 0; i < 200000; ++i )
    {
        const float strength = unit( random );
        const float height = 30.0f * unit( random );
        const float angle = 6.2831853f * unit( random );
        const glm::vec3 from_root( 8.0f * unit( random ) - 4.0f, height, 8.0f * unit( random ) - 4.0f );
        const glm::vec3 base( 1000.0f * unit( random ), 100.0f * unit( random ), 1000.0f * unit( random ) );
        const float moved = glm::length( wind::offset( from_root, base, 6.2831853f * unit( random ), i % 2 == 0, { std::cos( angle ), std::sin( angle ) }, strength, 1000.0f * unit( random ) ) );
        const float reach = wind::reach( height, strength );
        inside = inside && moved <= reach + 1e-5f;
        most = std::max( most, reach > 0.05f ? moved / reach : 0.0f );
    }
    CHECK( inside );
    CHECK( most > 0.9f );
    CHECK( wind::reach( 20.0f, 0.0f ) == 0.0f );
    for( float height = 0.0f; height < 60.0f; height += 0.5f )   // 高いほど大きい(塊のふるいは、一番大きい木の揺れを使う)
    {
        CHECK( wind::reach( height + 0.5f, 0.3f ) >= wind::reach( height, 0.3f ) );
    }
    CHECK( wind::offset( { 0.0f, 20.0f, 0.0f }, glm::vec3( 0.0f ), 0.0f, true, { 1.0f, 0.0f }, 0.0f, 3.0f ) == glm::vec3( 0.0f ) );
}

TEST_CASE( "shader::foliage_far_scale: grow_start まで 1、grow_end で 1 + far_grow、その間はなめらか" )
{
    CHECK( shader::foliage_far_scale( 100.0f, 0.3f, 300.0f, 1500.0f ) == 1.0f );
    CHECK( shader::foliage_far_scale( 900.0f, 0.3f, 300.0f, 1500.0f ) == doctest::Approx( 1.15f ) );
    CHECK( shader::foliage_far_scale( 5000.0f, 0.3f, 300.0f, 1500.0f ) == doctest::Approx( 1.3f ) );
    CHECK( shader::foliage_far_scale( 5000.0f, 0.0f, 300.0f, 1500.0f ) == 1.0f );   // 大きくしない
}

TEST_CASE_FIXTURE( renderer_fixture, "terrain::gpu_foliage: 塊ごとに植物を囲む球を持ち、書き換えで作り直す" )
{
    terrain::gpu_foliage foliage( *device );
    std::vector<terrain::foliage_instance> trees( 10 );
    for( u32 i = 0; i < trees.size(); ++i )
    {
        trees[ i ].position = glm::vec3( float( i ) * 2.0f, 0.0f, 0.0f );
    }
    trees[ 9 ].scale = 2.0f;
    foliage.reset( trees, std::vector<u32>{ 0, 4, 4, 10 } );
    REQUIRE( foliage.chunks().size() == 2u );   // 空の塊は持たない
    CHECK( foliage.chunks()[ 0 ].first == 0u );
    CHECK( foliage.chunks()[ 0 ].count == 4u );
    CHECK( foliage.chunks()[ 0 ].center.x == 3.0f );
    CHECK( foliage.chunks()[ 0 ].radius == 3.0f );
    CHECK( foliage.chunks()[ 1 ].first == 4u );
    CHECK( foliage.chunks()[ 1 ].count == 6u );
    CHECK( foliage.chunks()[ 1 ].max_scale == 2.0f );

    // 塊をまるごと書き換えると作り直す(消した植物は数えない)
    std::vector<terrain::gpu_foliage_instance> all;
    for( u32 i = 0; i < 4; ++i )
    {
        all.push_back( terrain::pack_foliage( { .position = glm::vec3( float( i ), 0.0f, 0.0f ), .scale = i < 2 ? 1.0f : 0.0f } ) );
    }
    foliage.update( { .first = 0, .instances = all } );
    CHECK( foliage.chunks()[ 0 ].center.x == 0.5f );
    CHECK( foliage.chunks()[ 0 ].radius == 0.5f );
    CHECK( foliage.chunks()[ 1 ].max_scale == 2.0f );
    // 一部なら広げる
    foliage.update( { .first = 5, .instances = { terrain::pack_foliage( { .position = glm::vec3( 100.0f, 0.0f, 0.0f ), .scale = 3.0f } ) } } );
    CHECK( foliage.chunks()[ 1 ].max_scale == 3.0f );
    CHECK( foliage.chunks()[ 1 ].center.x + foliage.chunks()[ 1 ].radius >= 100.0f );
    CHECK( foliage.chunks()[ 1 ].center.x - foliage.chunks()[ 1 ].radius <= 8.0f );

    foliage.reset( trees );   // 塊の並びが無ければ全部で 1 つ
    REQUIRE( foliage.chunks().size() == 1u );
    CHECK( foliage.chunks()[ 0 ].count == 10u );
    foliage.clear();
    CHECK( foliage.chunks().empty() );
}

TEST_CASE( "render::compute_shadow_cascades: receivers は、影がカメラに見える所へ届く物を捨てず、届かない物の多くを捨てる" )
{
    std::mt19937 random( 7 );
    std::uniform_real_distribution<float> unit( 0.0f, 1.0f );
    const shadow_settings settings{ .distance = 1500.0f };
    u32 culled = 0;
    u32 tried = 0;
    for( u32 scene = 0; scene < 20; ++scene )
    {
        const glm::vec3 eye( 100.0f, 200.0f, -50.0f );
        const float yaw = unit( random ) * 6.28f;
        const glm::vec3 look( std::cos( yaw ), -0.9f * unit( random ), std::sin( yaw ) );
        const float sun_yaw = unit( random ) * 6.28f;
        const glm::vec3 light = glm::normalize( glm::vec3( std::cos( sun_yaw ), -0.2f - 2.0f * unit( random ), std::sin( sun_yaw ) ) );
        const glm::mat4 view = glm::lookAt( eye, eye + look, glm::vec3( 0, 1, 0 ) );
        const glm::mat4 projection = math::perspective_reversed_z( glm::radians( 50.0f ), 1.8f, 0.5f );
        const shadow_cascade_set set = compute_shadow_cascades( view, projection, light, settings );
        const glm::mat4 to_world = glm::inverse( view );
        const auto cut = [ & ]( u32 cascade, glm::vec3 center, float radius ) {
            return std::ranges::any_of( set.cascades[ cascade ].receivers,
                                        [ & ]( const glm::vec4& p ) { return glm::dot( glm::vec3( p ), center ) + p.w < -radius; } );
        };
        for( u32 i = 0; i < set.count; ++i )
        {
            const shadow_cascade& c = set.cascades[ i ];
            const float before = i > 0 ? set.cascades[ i - 1 ].split_far - set.cascades[ i - 1 ].split_near : 0.0f;
            const float start = i > 0 ? c.split_near - before * settings.blend_ratio : c.split_near;
            for( u32 k = 0; k < 500; ++k )
            {
                // 画面に見える点(このカスケードを読む区間)から光の方へ戻った線の上に触れる球は、影を落とすので捨てない
                const float depth = glm::mix( start, c.split_far, unit( random ) );
                const glm::vec2 ndc( unit( random ) * 2.0f - 1.0f, unit( random ) * 2.0f - 1.0f );
                const glm::vec3 seen( to_world * glm::vec4( ndc.x * depth / projection[ 0 ][ 0 ], ndc.y * depth / projection[ 1 ][ 1 ], -depth, 1.0f ) );
                const float radius = 0.2f + 10.0f * unit( random );
                const glm::vec3 side = glm::normalize( glm::vec3( unit( random ), unit( random ), unit( random ) ) - 0.5f );
                const glm::vec3 caster = seen - light * ( unit( random ) * 500.0f ) + side * ( radius * 0.99f );
                CHECK_FALSE( cut( i, caster, radius ) );
                // カスケードの円の中の、でたらめな所
                const glm::vec3 center( glm::inverse( c.view_projection ) * glm::vec4( ndc, unit( random ), 1.0f ) );
                culled += cut( i, center, 1.0f ) ? 1u : 0u;
                ++tried;
            }
        }
    }
    CHECK( culled > tried / 4 );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.foliage・ne.foliage_shadows: GPU でカリングし、種類ごとに間接描画する" )
{
    terrain::register_features( registry );
    mesh_asset mesh = meshes.load( guid{ 0, 4 } );   // LOD 3 つ(誤差 0、0.1、0.2)
    test::pump_until( [ & ] { return mesh.ready(); }, [ & ] { meshes.update(); } );
    const gpu_mesh& m = *mesh.get();
    u32 draws_per_kind = 0;
    for( const gpu_lod& level : m.lods )
    {
        draws_per_kind += static_cast<u32>( level.submeshes.size() );
    }

    terrain::gpu_foliage foliage( *device );
    std::vector<terrain::foliage_instance> trees;
    for( u32 i = 0; i < 100; ++i )
    {
        trees.push_back( { .position = glm::vec3( float( i % 10 ) * 3.0f, 0.0f, float( i / 10 ) * 3.0f ), .yaw = float( i ), .scale = 1.0f, .kind = i % 2 } );
    }
    foliage.reset( trees );
    REQUIRE( foliage.count() == 100 );

    std::vector<terrain::foliage_kind> kinds = { { .lods = { { .mesh = mesh } }, .max_distance = 500.0f, .fade = 0.2f, .shadows = true },
                                                      { .lods = { { .mesh = {} } }, .max_distance = 500.0f, .fade = 0.2f, .shadows = true } };   // 読めていない種類
    u64 kinds_revision = 1;   // 種類を変えたら進める(表を作り直す)
    terrain::foliage_look look;
    struct foliage_parameter final : render_feature
    {
        terrain::foliage_view source;
        const terrain::foliage_look* look = nullptr;
        const std::vector<terrain::foliage_kind>* kinds = nullptr;
        const u64* revision = nullptr;
        void prepare_view( render_view& view ) override
        {
            terrain::foliage_view v = source;
            v.look = *look;
            v.kinds = *kinds;
            v.kinds_revision = *revision;
            view.parameters.set( v );
        }
        void build( render_graph&, rg_blackboard&, const render_view& ) override {}
    };
    registry.add( "test.foliage_view", [ & ]( const feature_context& ) -> result<std::unique_ptr<render_feature>> {
        auto feature = std::make_unique<foliage_parameter>();
        feature->source = { .foliage = &foliage, .kinds = {}, .look = {} };
        feature->look = &look;
        feature->kinds = &kinds;
        feature->revision = &kinds_revision;
        return std::unique_ptr<render_feature>( std::move( feature ) );
    } );
    const auto pipeline = create_pipeline( R"(
prepare      foliage_view    test.foliage_view
prepare      scene_upload    ne.scene_upload
opaque       opaque          ne.gbuffer
opaque       foliage         ne.foliage
after_opaque shadows         ne.directional_shadows
after_opaque foliage_shadows ne.foliage_shadows
lighting     lighting        ne.lighting
output       tonemap         ne.tonemap
output       output          ne.output
)" );
    render( *pipeline, glm::vec3( 15.0f, 20.0f, 60.0f ) );
    INFO( fake.dump() );

    const auto count_lines = [ & ]( std::string_view prefix ) {
        return std::ranges::count_if( fake.log, [ & ]( const std::string& line ) { return line.starts_with( prefix ); } );
    };
    // メイン: 数える(1 つの塊 100 本 → 仕事 2 つ)・先頭・書く。影: カスケードの仕事をまとめて(数える・書くで同じ数)
    CHECK( count_lines( "dispatch 2 1 1" ) >= 2 );
    // 影の仕事(視点ごとに続いた 64 本まで。塊は 1 つなので、残ったカスケードごとに 64 本と 36 本)
    const auto shadow_jobs = [ & ] {
        std::vector<shader::foliage_job> list;
        u32 count = 0;
        if( const auto found = fake.last_constants.find( "ne.foliage_count.cs" ); found != fake.last_constants.end() )   // 影が後
        {
            shader::foliage_cull_constants c{};
            REQUIRE( found->second.size() * sizeof( u32 ) == sizeof( c ) );
            std::memcpy( &c, found->second.data(), sizeof( c ) );
            count = c.job_count;
        }
        for( const auto& [ handle, buffer ] : fake.buffers )
        {
            if( buffer.name == "rg.foliage_shadow.jobs" )
            {
                list.resize( count );
                std::memcpy( list.data(), buffer.data.data(), count * sizeof( shader::foliage_job ) );
            }
        }
        return list;
    };
    const std::vector<shader::foliage_job> cull_jobs = shadow_jobs();
    REQUIRE( !cull_jobs.empty() );
    CHECK( cull_jobs.size() <= 8u );
    CHECK( cull_jobs.size() % 2 == 0 );
    for( std::size_t i = 0; i + 1 < cull_jobs.size(); i += 2 )
    {
        CHECK( cull_jobs[ i ].first == 0u );
        CHECK( cull_jobs[ i ].count == 64u );
        CHECK( cull_jobs[ i + 1 ].first == 64u );
        CHECK( cull_jobs[ i + 1 ].count == 36u );
        CHECK( cull_jobs[ i ].view == cull_jobs[ i + 1 ].view );
        CHECK( cull_jobs[ i ].view < 4u );
    }
    CHECK( count_lines( "dispatch 1 1 1" ) >= 2 );
    // 描けるのは 1 つ目の種類だけ: メインでデプスプリパスと GBuffer に 1 回ずつ、カスケードごとに 1 回。コマンドは LOD とサブメッシュの数
    const std::string indirect_line = std::format( "execute_indirect {} ", draws_per_kind );
    CHECK( count_lines( indirect_line ) == 6 );

    // 種類の表: LOD を使い始める距離は誤差 × 倍率(LOD 0 は 0)、組は種類ごとに LOD の数
    bool found_kinds = false;
    for( const auto& [ handle, buffer ] : fake.buffers )
    {
        if( buffer.name.find( "foliage.kinds" ) != std::string::npos && buffer.data.size() >= 2 * sizeof( shader::foliage_kind ) )
        {
            shader::foliage_kind k[ 2 ];
            std::memcpy( k, buffer.data.data(), sizeof( k ) );
            found_kinds = k[ 0 ].lod_count == 3 && k[ 0 ].first_bucket == 0 && k[ 0 ].lod_distance[ 0 ].x == 0.0f && k[ 0 ].lod_distance[ 0 ].y > 0.0f &&
                          k[ 0 ].lod_distance[ 0 ].z == doctest::Approx( k[ 0 ].lod_distance[ 0 ].y * 2.0f ) && k[ 0 ].max_distance == 500.0f &&
                          k[ 0 ].fade_start == doctest::Approx( 400.0f ) && k[ 1 ].lod_count == 0;
        }
    }
    CHECK( found_kinds );

    // 種類が変わらなければ表を作り直さない(同じバッファを使い続ける)
    const auto kinds_buffers = [ & ] {
        std::vector<std::string> names;
        for( const auto& [ handle, buffer ] : fake.buffers )
        {
            if( buffer.name.ends_with( ".kinds" ) )
            {
                names.push_back( std::format( "{}:{}", buffer.name, handle ) );
            }
        }
        std::ranges::sort( names );
        return names;
    };
    const std::vector<std::string> before = kinds_buffers();
    CHECK( before.size() == 2 );   // ne.foliage・ne.foliage_shadows
    render( *pipeline, glm::vec3( 15.0f, 20.0f, 60.0f ) );
    CHECK( kinds_buffers() == before );

    // b1: 地形が無ければ覆いは使わない(番号は invalid_index)
    look.shade_cover = 0;
    look.moss_cover = 1;
    render( *pipeline, glm::vec3( 15.0f, 20.0f, 60.0f ) );
    bool found_frame = false;
    for( const auto& [ name, bytes ] : fake.last_constant_buffers )
    {
        if( bytes.size() == sizeof( shader::foliage_frame ) )
        {
            shader::foliage_frame frame{};
            std::memcpy( &frame, bytes.data(), sizeof( frame ) );
            found_frame = found_frame || ( frame.shade_cover == shader::invalid_index && frame.moss_cover == shader::invalid_index );
        }
    }
    CHECK( found_frame );
    look.shade_cover = -1;
    look.moss_cover = -1;

    // 影を切ると影のパスは無い
    look.shadows = false;
    render( *pipeline, glm::vec3( 15.0f, 20.0f, 60.0f ) );
    CHECK( count_lines( indirect_line ) == 2 );
    look.shadows = true;

    // 隠れているかは、メインのカメラのカリングだけが先に描いた深度のピラミッドで調べる(影は調べない)。occlusion を切ると調べない
    const auto cull_pyramid = [ & ]( bool shadows ) {   // 最後に数えたカリング(影があれば影)のピラミッドの番号
        look.shadows = shadows;
        fake.last_constants.clear();
        render( *pipeline, glm::vec3( 15.0f, 20.0f, 60.0f ) );
        look.shadows = true;
        shader::foliage_cull_constants c{};
        const auto found = fake.last_constants.find( "ne.foliage_count.cs" );
        REQUIRE( found != fake.last_constants.end() );
        std::memcpy( &c, found->second.data(), sizeof( c ) );
        return c.pyramid;
    };
    CHECK( cull_pyramid( false ) != shader::invalid_index );
    CHECK( cull_pyramid( true ) == shader::invalid_index );
    REQUIRE( pipeline->set_parameter( "foliage", "occlusion", "false" ) );
    CHECK( cull_pyramid( false ) == shader::invalid_index );
    REQUIRE( pipeline->set_parameter( "foliage", "occlusion", "true" ) );

    // LOD ごとに別のメッシュ(使い始める距離はそのまま)と、葉の板(透かし・両面のスロット)の種類
    mesh_asset small = meshes.load( guid{ 0, 1 } );        // サブメッシュ 2 つ
    mesh_asset leaves = meshes.load( guid{ 0, 8 } );       // スロット opaque・masked・double_sided
    test::pump_until( [ & ] { return small.ready() && leaves.ready(); }, [ & ] { meshes.update(); } );
    kinds.push_back( { .lods = { { .mesh = small, .distance = 0.0f }, { .mesh = mesh, .distance = 50.0f } }, .max_distance = 500.0f } );
    kinds.push_back( { .lods = { { .mesh = leaves, .distance = 0.0f, .materials = slot_materials() } }, .max_distance = 500.0f, .shadows = false,
                       .ground_follow = 1.5f } );   // 地面に沿わせる(地形が無いのでシェーダーは沿わせない)
    ++kinds_revision;
    render( *pipeline, glm::vec3( 15.0f, 20.0f, 60.0f ) );
    // メイン(デプスプリパスと GBuffer で同じ): 1 つ目の種類 1 回、LOD ごとのメッシュの種類は LOD ごとに 1 回(2 つ)、葉の板の種類は
    // 不透明 1 回と葉の板 1 回。影: 葉の板の種類は影を落とさないので、カスケードごとに 3 回
    const auto foliage_indirect = [ & ] {   // ne.gbuffer の間接描画はカウントのバッファを使う(植物は使わない)
        return std::ranges::count_if( fake.log, []( const std::string& line ) { return line.starts_with( "execute_indirect " ) && line.find( "count" ) == std::string::npos; } );
    };
    CHECK( foliage_indirect() == 2 * 5 + 4 * 3 );
    CHECK( count_lines( "execute_indirect 2 " ) >= 2 * 5 );   // LOD ごとのメッシュ: LOD 0 のサブメッシュ 2 つずつ
    bool found_lods = false;
    for( const auto& [ handle, buffer ] : fake.buffers )
    {
        if( buffer.name.find( "foliage.kinds" ) != std::string::npos && buffer.data.size() >= 4 * sizeof( shader::foliage_kind ) )
        {
            shader::foliage_kind k[ 4 ];
            std::memcpy( k, buffer.data.data(), sizeof( k ) );
            found_lods = found_lods || ( k[ 2 ].lod_count == 2 && k[ 2 ].first_bucket == 3 && k[ 2 ].lod_distance[ 0 ].x == 0.0f &&
                                         k[ 2 ].lod_distance[ 0 ].y == 50.0f && k[ 3 ].lod_count == 1 && k[ 3 ].shadows == 0u &&
                                         k[ 2 ].ground_follow == 0.0f && k[ 3 ].ground_follow == 1.5f );
        }
    }
    CHECK( found_lods );
    // 最後の種類は、不透明のサブメッシュ(描くものの 11 番目)と葉の板の 2 つ(12・13 番目)を別のパイプラインで描く
    CHECK( count_lines( std::format( "execute_indirect 1 {}", 10 * sizeof( shader::foliage_arguments ) ) ) >= 1 );
    CHECK( count_lines( std::format( "execute_indirect 2 {}", 11 * sizeof( shader::foliage_arguments ) ) ) >= 1 );
    kinds.resize( 2 );
    ++kinds_revision;

    // 書き換え: 次のフレームの最初に送る
    terrain::foliage_patch patch{ .first = 10, .instances = { terrain::pack_foliage( { .position = glm::vec3( 7.0f ), .scale = 0.0f } ) } };
    foliage.update( patch );
    foliage.update( { .first = 100, .instances = { {} } } );   // 範囲の外は捨てる
    CHECK( foliage.pending_patches() == 1 );
    render( *pipeline, glm::vec3( 15.0f, 20.0f, 60.0f ) );
    CHECK( foliage.pending_patches() == 0 );
    bool updated = false;
    for( const auto& [ handle, buffer ] : fake.buffers )
    {
        if( buffer.name == "ne.foliage.instances" )
        {
            terrain::gpu_foliage_instance t{};
            std::memcpy( &t, buffer.data.data() + 10 * sizeof( t ), sizeof( t ) );
            updated = t.position == glm::vec3( 7.0f ) && ( ( t.packed >> 16 ) & 0xFFu ) == 0u;
        }
    }
    CHECK( updated );

    // 塊がどの視点からも外れれば、調べるディスパッチは無い(描く引数は 0 本で書く)。ピラミッドを作るディスパッチと数が重なるので occlusion は切る
    REQUIRE( pipeline->set_parameter( "foliage", "occlusion", "false" ) );
    const auto cull_dispatches = [ & ] { return count_lines( "dispatch 2 1 1" ); };
    render( *pipeline, glm::vec3( 90000.0f, 20.0f, 60.0f ) );
    CHECK( cull_dispatches() == 0 );
    CHECK( count_lines( indirect_line ) == 6 );

    // 植物が無ければ何もしない
    foliage.clear();
    render( *pipeline, glm::vec3( 15.0f, 20.0f, 60.0f ) );
    CHECK( count_lines( indirect_line ) == 0 );
    CHECK( count_lines( "dispatch 2 1 1" ) == 0 );
}
