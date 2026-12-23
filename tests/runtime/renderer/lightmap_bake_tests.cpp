// ne.lightmaps のベイク: lightmap_bake を入れている間、ページごとに ラスター → パストレーシング(samples_per_frame ずつ)→ 最終処理 → 読み戻し。
// ne.gbuffer はライトマップ(lightmap_view)を読み終わっていれば、ページの表をフレームの定数に入れる
// 加速構造(scene_tlas_complete)が無いフレームは待つ。DXR に対応していなければ失敗。
// 照度のボリュームのプローブ(lightmap_bake::probes)は、ページの後に まとまりごとに 位置を送る → トレース → 読み戻し

#include "renderer_fixture.h"
#include "support/wait.h"

#include "interop/gbuffer.h"
#include "interop/lightmaps.h"

#include <cstring>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

namespace
{
    constexpr std::string_view lightmap_pipeline = R"(
prepare      scene_upload ne.scene_upload
prepare      raytracing   ne.scene_raytracing
opaque       opaque       ne.gbuffer
after_opaque lightmaps    ne.lightmaps samples=4 samples_per_frame=2 bounces=3 denoise_passes=2 dilation=1 probe_samples=4 probe_samples_per_frame=2
lighting     lighting     ne.lighting
output       output       ne.output
)";

    struct lightmap_fixture : renderer_fixture
    {
        mesh_asset floor = meshes.load( guid{ 0, 10 } );

        lightmap_fixture()
        {
            test::pump_until( [ & ] { return floor.ready(); }, [ & ] { meshes.update(); } );
        }

        void enable_raytracing()
        {
            fake.caps.raytracing_tier = 0x11;
            fake.caps.shader_model = 0x65;
        }

        // 静的な床を 2 つ置き、2 ページに分けてベイクする
        void request( u64 id )
        {
            lightmap_bake bake{ .request = id, .page_resolution = 16, .page_count = 2 };
            for( u32 i = 0; i < 2; ++i )
            {
                const entt::entity e = scene.registry().create();
                scene.registry().emplace<scene::transform>( e, scene::transform{ .position = glm::vec3( 4.0f * static_cast<float>( i ), 0.0f, 0.0f ) } );
                scene.registry().emplace<scene::mesh_renderer>( e, scene::mesh_renderer{ .mesh = floor, .static_object = true } );
                bake.targets.push_back( { .mesh = floor,
                                          .world = glm::translate( glm::mat4( 1.0f ), glm::vec3( 4.0f * static_cast<float>( i ), 0.0f, 0.0f ) ),
                                          .page = i,
                                          .scale_offset = glm::vec4( 0.5f, 0.5f, 0.25f, 0.25f ) } );
            }
            lightmap = std::move( bake );
        }

        bool ran( std::string_view shader_name ) const { return fake.last_constants.contains( shader_name ); }
    };
}

TEST_CASE_FIXTURE( lightmap_fixture, "ne.lightmaps: ページごとにラスター → 埋まったテクセルをずらす → トレース → 最終処理と読み戻し。終わったページの値を返す" )
{
    enable_raytracing();
    request( 7 );
    const auto p = create_pipeline( lightmap_pipeline );

    std::vector<std::string> order;   // フレームごとに動いたパス
    for( int frame = 0; frame < 60 && ( lightmap_results.empty() || lightmap_results.back().state != lightmap_bake_state::finished ); ++frame )
    {
        render( *p );
        INFO( fake.dump() );
        for( const std::string_view shader_name : { "ne.lightmap_raster.cs", "ne.lightmap_relocate.cs", "ne.lightmap_trace.cs", "ne.lightmap_pack.cs" } )
        {
            if( ran( shader_name ) )
            {
                order.emplace_back( shader_name );
            }
        }
        if( ran( "ne.lightmap_raster.cs" ) )
        {
            CHECK( ran( "ne.lightmap_clear.cs" ) );
            const std::vector<u32>& raster = fake.last_constants.at( "ne.lightmap_raster.cs" );   // shader::lightmap_raster_constants
            REQUIRE( raster.size() == 4 );
            CHECK( raster[ 2 ] == 16 );   // page_size
            CHECK( raster[ 3 ] == 1 );    // 最後は縁のテクセル
            CHECK( fake.count( "dispatch 1 1 1" ) >= 2 );   // 三角形 2 つ(1 グループ)× 中と縁
        }
        if( ran( "ne.lightmap_relocate.cs" ) )
        {
            const std::vector<u32>& relocate = fake.last_constants.at( "ne.lightmap_relocate.cs" );   // shader::lightmap_relocate_constants
            REQUIRE( relocate.size() == 9 );
            CHECK( relocate[ 0 ] >= 2000 );   // TLAS
            CHECK( relocate[ 6 ] == 16 );     // page_size
            CHECK( ran( "ne.lightmap_trace.cs" ) );   // ずらしてからトレース(同じフレーム)
        }
        if( ran( "ne.lightmap_trace.cs" ) )
        {
            const std::vector<u32>& trace = fake.last_constants.at( "ne.lightmap_trace.cs" );   // shader::lightmap_trace_constants
            REQUIRE( trace.size() == 11 );
            CHECK( trace[ 0 ] >= 2000 );   // 偽の rhi の TLAS の番号
            CHECK( trace[ 9 ] == 2 );      // samples(このフレーム)
            CHECK( trace[ 10 ] == 3 );      // bounces(経路で光を集める面の数)
            CHECK( fake.last_constant_buffers.contains( "ne.lightmap_trace.cs" ) );   // 当たった面を照らす光
        }
        if( ran( "ne.lightmap_pack.cs" ) )
        {
            CHECK( ran( "ne.lightmap_resolve.cs" ) );
            CHECK( ran( "ne.lightmap_denoise.cs" ) );
            CHECK( ran( "ne.lightmap_dilate.cs" ) );
            CHECK( ran( "ne.lightmap_encode.cs" ) );
            CHECK( fake.count( "copy " ) == 1 );   // 読み戻し(BC6H 256 バイト + RGBA8 1024 バイト)
        }
    }
    REQUIRE_FALSE( lightmap_results.empty() );
    CHECK( lightmap_results.back().state == lightmap_bake_state::finished );
    CHECK( lightmap_results.back().progress == doctest::Approx( 1.0f ) );

    // 2 ページ: ラスター → 埋まったテクセルをずらしてトレース → トレース(4 見本 ÷ 2)→ 最終処理
    const std::vector<std::string> one_page = { "ne.lightmap_raster.cs", "ne.lightmap_relocate.cs", "ne.lightmap_trace.cs", "ne.lightmap_trace.cs",
                                                "ne.lightmap_pack.cs" };
    std::vector<std::string> expected = one_page;
    expected.insert( expected.end(), one_page.begin(), one_page.end() );
    CHECK( order == expected );

    std::vector<u32> pages;
    float previous = 0.0f;
    for( const lightmap_bake_result& r : lightmap_results )
    {
        CHECK( r.request == 7 );
        CHECK( r.page_count == 2 );
        CHECK( r.progress >= previous );
        previous = r.progress;
        if( r.values )
        {
            pages.push_back( r.values->page );
            CHECK( r.values->resolution == 16 );
            CHECK( r.values->color.size() == 16u * 16u );   // BC6H(4×4 で 16 バイト)
            CHECK( r.values->direction.size() == 16u * 16u * 4u );
        }
    }
    CHECK( pages == std::vector<u32>{ 0, 1 } );

    // 終わった後は何もしない
    lightmap_results.clear();
    render( *p );
    CHECK_FALSE( ran( "ne.lightmap_trace.cs" ) );
    CHECK( lightmap_results.empty() );
}

TEST_CASE_FIXTURE( lightmap_fixture, "ne.lightmaps: 入れるのをやめると止め、request を変えると初めから。DXR に対応していなければ失敗" )
{
    SUBCASE( "止める・やり直す" )
    {
        enable_raytracing();
        request( 1 );
        const auto p = create_pipeline( lightmap_pipeline );
        for( int i = 0; i < 4; ++i )
        {
            render( *p );
        }
        const std::optional<lightmap_bake> kept = lightmap;
        lightmap.reset();
        lightmap_results.clear();
        render( *p );
        CHECK( lightmap_results.empty() );
        CHECK_FALSE( ran( "ne.lightmap_trace.cs" ) );

        lightmap = kept;
        lightmap->request = 2;
        bool rastered = false;
        for( int i = 0; i < 4 && !rastered; ++i )
        {
            render( *p );
            rastered = ran( "ne.lightmap_raster.cs" );
        }
        CHECK( rastered );
        REQUIRE_FALSE( lightmap_results.empty() );
        CHECK( lightmap_results.back().request == 2 );
        CHECK( lightmap_results.back().page == 0 );
    }
    SUBCASE( "DXR に対応していない" )
    {
        request( 3 );
        const auto p = create_pipeline( lightmap_pipeline );
        render( *p );
        REQUIRE( lightmap_results.size() == 1 );
        CHECK( lightmap_results[ 0 ].state == lightmap_bake_state::failed );
        CHECK_FALSE( lightmap_results[ 0 ].error.empty() );
        render( *p );   // 同じ要求は繰り返さない
        CHECK( lightmap_results.size() == 1 );
    }
}

TEST_CASE_FIXTURE( lightmap_fixture, "ne.gbuffer: lightmap_view を読み終わっていれば、ページの表・数とインスタンスの割り当てをフレームの定数に入れる" )
{
    const auto p = create_pipeline( R"(
prepare  scene_upload ne.scene_upload
opaque   opaque       ne.gbuffer
lighting lighting     ne.lighting
output   output       ne.output
)" );
    const auto frame_of = [ & ]() {
        const std::vector<std::byte>& bytes = fake.last_constant_buffers.at( "ne.gbuffer" );   // shader::gbuffer_frame
        REQUIRE( bytes.size() == sizeof( shader::gbuffer_frame ) );
        shader::gbuffer_frame frame{};
        std::memcpy( &frame, bytes.data(), sizeof( frame ) );
        return frame;
    };
    render( *p );
    CHECK( frame_of().lightmap_pages == shader::invalid_index );   // 無し

    lightmap_assets lightmap_store( *device, database, *jobs );
    lightmap_textures = lightmap_view{ .lightmap = lightmap_store.load( guid{ 0, 11 } ) };
    render( *p );
    CHECK( frame_of().lightmap_pages == shader::invalid_index );   // 読み込み中
    test::pump_until( [ & ] { return lightmap_textures->lightmap.ready(); }, [ & ] { lightmap_store.update(); } );
    render( *p );
    const shader::gbuffer_frame frame = frame_of();
    CHECK( frame.lightmap_pages == lightmap_textures->lightmap.get()->pages_bindless );
    CHECK( frame.lightmap_page_count == 2 );
    CHECK( frame.instance_lightmaps != shader::invalid_index );
    lightmap_textures.reset();
}

TEST_CASE_FIXTURE( lightmap_fixture, "ne.lightmaps: 照度のボリュームのプローブを 位置を送る → 0 にしてトレース → トレース → 読み戻し でベイクし、まとまりの値を返す" )
{
    enable_raytracing();
    const entt::entity e = scene.registry().create();   // 加速構造に入る静的な物
    scene.registry().emplace<scene::transform>( e );
    scene.registry().emplace<scene::mesh_renderer>( e, scene::mesh_renderer{ .mesh = floor, .static_object = true } );
    lightmap = lightmap_bake{ .request = 9,
                              .page_resolution = 16,
                              .page_count = 0,
                              .targets = {},
                              .probes = { glm::vec3( 0.0f, 1.0f, 0.0f ), glm::vec3( 1.0f, 1.0f, 0.0f ), glm::vec3( 2.0f, 1.0f, 0.0f ) } };
    const auto p = create_pipeline( lightmap_pipeline );

    std::vector<std::string> order;
    for( int frame = 0; frame < 60 && ( lightmap_results.empty() || lightmap_results.back().state != lightmap_bake_state::finished ); ++frame )
    {
        render( *p );
        INFO( fake.dump() );
        if( ran( "ne.irradiance_probe_clear.cs" ) )
        {
            order.emplace_back( "clear" );
        }
        if( ran( "ne.irradiance_probe_trace.cs" ) )
        {
            order.emplace_back( "trace" );
            const std::vector<u32>& trace = fake.last_constants.at( "ne.irradiance_probe_trace.cs" );   // shader::irradiance_probe_trace_constants
            REQUIRE( trace.size() == 11 );
            CHECK( trace[ 0 ] >= 2000 );   // 偽の rhi の TLAS の番号
            CHECK( trace[ 7 ] == 3 );      // probe_count
            CHECK( trace[ 9 ] == 2 );      // samples(このフレーム)
            CHECK( trace[ 10 ] == 3 );     // bounces
            CHECK( fake.last_constant_buffers.contains( "ne.irradiance_probe_trace.cs" ) );   // 当たった面を照らす光
        }
        CHECK_FALSE( ran( "ne.lightmap_raster.cs" ) );   // ページは無い
    }
    REQUIRE_FALSE( lightmap_results.empty() );
    CHECK( lightmap_results.back().state == lightmap_bake_state::finished );
    CHECK( order == std::vector<std::string>{ "clear", "trace", "trace" } );
    const auto with_probes = std::ranges::find_if( lightmap_results, []( const lightmap_bake_result& r ) { return r.probes.has_value(); } );
    REQUIRE( with_probes != lightmap_results.end() );
    CHECK( with_probes->probes->first == 0 );
    CHECK( with_probes->probes->sh.size() == 3 );
    CHECK( with_probes->probes->back_ratio.size() == 3 );
}
