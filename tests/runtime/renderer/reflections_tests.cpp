// ne.reflections(画面内と DXR のスペキュラ反射)と ne.debug.reflections: DXR に対応していないとき・TLAS が無いときは画面内だけ、
// method、段の並びと大きさ、深度のピラミッド、パラメータ、ne.lighting が specular_reflection を読むこと、C++ とシェーダーが共有する式

#include "renderer_fixture.h"

#include "ne/interop/sampling.h"
#include "ne/interop/screen_trace.h"

#include "interop/debug_view.h"
#include "interop/depth_pyramid.h"
#include "interop/lighting.h"
#include "interop/reflections.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <vector>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

namespace
{
    template <typename T>
    T last_frame( const test::fake_device& fake, std::string_view pipeline )
    {
        const auto found = fake.last_constant_buffers.find( pipeline );
        REQUIRE_MESSAGE( found != fake.last_constant_buffers.end(), pipeline );
        REQUIRE( found->second.size() == sizeof( T ) );
        T value;
        std::memcpy( &value, found->second.data(), sizeof( T ) );
        return value;
    }

    constexpr std::string_view reflections_pipeline = R"(
prepare      scene_upload ne.scene_upload
prepare      raytracing   ne.scene_raytracing
opaque       opaque       ne.gbuffer
after_opaque reflections  ne.reflections
lighting     lighting     ne.lighting
output       output       ne.output
)";

    struct reflections_fixture : renderer_fixture
    {
        void enable_raytracing()
        {
            fake.caps.raytracing_tier = 0x11;
            fake.caps.shader_model = 0x65;
        }

        void make_static()
        {
            const entt::entity first = *scene.registry().view<scene::mesh_renderer>().begin();
            scene.registry().patch<scene::mesh_renderer>( first, []( scene::mesh_renderer& m ) { m.static_object = true; } );
        }

        u32 lighting_reflection() const { return last_frame<shader::lighting_frame>( fake, "ne.lighting.cs" ).specular_reflection; }
    };
}

TEST_CASE_FIXTURE( reflections_fixture, "ne.reflections: DXR 1.1 に対応していなければ DXR のシェーダーを作らず、画面内だけで求める" )
{
    const auto pipeline = create_pipeline( reflections_pipeline );
    REQUIRE( pipeline );
    make_static();
    render( *pipeline );
    CHECK_FALSE( fake.last_constants.contains( "ne.reflections_trace.cs" ) );
    CHECK( fake.last_constants.contains( "ne.depth_pyramid.cs" ) );
    const shader::reflections_trace_frame traced = last_frame<shader::reflections_trace_frame>( fake, "ne.reflections_screen.cs" );
    CHECK( traced.screen.pyramid != shader::invalid_index );
    CHECK( traced.screen.gbuffer_a != shader::invalid_index );
    CHECK( traced.screen.gbuffer_d != shader::invalid_index );
    CHECK( traced.screen.color != shader::invalid_index );
    CHECK( traced.screen.shadow_cascades == shader::invalid_index );   // 影が無い
    CHECK( traced.screen.shadow_map == shader::invalid_index );
    CHECK( fake.last_constants.contains( "ne.reflections_upsample.cs" ) );
    CHECK( lighting_reflection() != shader::invalid_index );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( reflections_fixture, "ne.reflections: TLAS が無ければ(動く物を入れず、静的な物が無ければ)画面内だけ" )
{
    enable_raytracing();
    const auto pipeline = create_pipeline( R"(
prepare      scene_upload ne.scene_upload
prepare      raytracing   ne.scene_raytracing dynamic_objects=false
opaque       opaque       ne.gbuffer
after_opaque reflections  ne.reflections
lighting     lighting     ne.lighting
output       output       ne.output
)" );
    REQUIRE( pipeline );
    render( *pipeline );
    CHECK_FALSE( fake.last_constants.contains( "ne.reflections_trace.cs" ) );
    CHECK( fake.last_constants.contains( "ne.reflections_screen.cs" ) );
    CHECK( lighting_reflection() != shader::invalid_index );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( reflections_fixture, "ne.reflections: hybrid は 2 フレーム目から、前のフレームのどこで求めたかを読む" )
{
    enable_raytracing();
    const auto pipeline = create_pipeline( reflections_pipeline );
    REQUIRE( pipeline );
    make_static();
    REQUIRE( pipeline->set_parameter( "reflections", "method", "hybrid" ) );
    render( *pipeline );
    CHECK( last_frame<shader::reflections_trace_frame>( fake, "ne.reflections_trace.cs" ).screen.previous_source == shader::invalid_index );
    render( *pipeline );
    const u32 previous = last_frame<shader::reflections_trace_frame>( fake, "ne.reflections_trace.cs" ).screen.previous_source;
    CHECK( previous != shader::invalid_index );
    CHECK( fake.errors.empty() );

    // 画面内だけでは読まない
    REQUIRE( pipeline->set_parameter( "reflections", "method", "screen" ) );
    render( *pipeline );
    render( *pipeline );
    CHECK( last_frame<shader::reflections_trace_frame>( fake, "ne.reflections_screen.cs" ).screen.previous_source == shader::invalid_index );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( reflections_fixture, "ne.reflections: method(raytrace は画面内を探さず、screen は DXR を使わない)" )
{
    enable_raytracing();
    const auto pipeline = create_pipeline( reflections_pipeline );
    REQUIRE( pipeline );
    make_static();
    REQUIRE( pipeline->set_parameter( "reflections", "method", "raytrace" ) );
    render( *pipeline );
    // DXR だけのシェーダー(画面内のコードを入れない)
    CHECK_FALSE( fake.last_constants.contains( "ne.reflections_trace.cs" ) );
    const shader::reflections_screen rays = last_frame<shader::reflections_trace_frame>( fake, "ne.reflections_rays.cs" ).screen;
    CHECK( rays.pyramid == shader::invalid_index );
    CHECK( rays.previous_source == shader::invalid_index );
    CHECK_FALSE( fake.last_constants.contains( "ne.depth_pyramid.cs" ) );
    CHECK_FALSE( fake.last_constants.contains( "ne.reflections_screen.cs" ) );
    CHECK( fake.errors.empty() );

    fake.last_constants.clear();
    fake.last_constant_buffers.clear();
    REQUIRE( pipeline->set_parameter( "reflections", "method", "screen" ) );
    REQUIRE( pipeline->set_parameter( "reflections", "screen_steps", "96" ) );
    REQUIRE( pipeline->set_parameter( "reflections", "thickness", "0.25" ) );
    render( *pipeline );
    CHECK_FALSE( fake.last_constants.contains( "ne.reflections_trace.cs" ) );
    const shader::reflections_screen screen = last_frame<shader::reflections_trace_frame>( fake, "ne.reflections_screen.cs" ).screen;
    CHECK( screen.pyramid != shader::invalid_index );
    CHECK( screen.steps == 96 );
    CHECK( screen.thickness == doctest::Approx( 0.25f ) );
    CHECK( lighting_reflection() != shader::invalid_index );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( reflections_fixture, "ne.reflections: 深度のピラミッドは 4 段ずつ 2 回で作り、影のマップがあれば画面内の当たりに使う" )
{
    enable_raytracing();
    const auto pipeline = create_pipeline( R"(
prepare      scene_upload ne.scene_upload
prepare      raytracing   ne.scene_raytracing
opaque       opaque       ne.gbuffer
after_opaque shadows      ne.directional_shadows
after_opaque reflections  ne.reflections
lighting     lighting     ne.lighting
output       output       ne.output
)" );
    REQUIRE( pipeline );
    make_static();
    REQUIRE( pipeline->set_parameter( "reflections", "method", "hybrid" ) );
    render( *pipeline );
    // 320x180: level 1 は 160x90(8x8 で 20x12)、level 5 は 10x6(2x1)。2 回目は level 4(20x12)を読む
    CHECK( fake.has( "dispatch 2 1 1" ) );
    const auto pyramid = fake.last_constants.find( "ne.depth_pyramid.cs" );
    REQUIRE( pyramid != fake.last_constants.end() );
    REQUIRE( pyramid->second.size() == sizeof( shader::depth_pyramid_constants ) / 4 );
    CHECK( pyramid->second[ 0 ] == shader::invalid_index );
    CHECK( pyramid->second[ 1 ] == 20 );
    CHECK( pyramid->second[ 2 ] == 12 );
    CHECK( pyramid->second[ 3 ] == 4 );

    const shader::reflections_screen screen = last_frame<shader::reflections_trace_frame>( fake, "ne.reflections_trace.cs" ).screen;
    CHECK( screen.pyramid != shader::invalid_index );
    CHECK( screen.pyramid_levels == 8 );
    CHECK( screen.steps == 48 );
    CHECK( screen.thickness == doctest::Approx( 0.1f ) );
    CHECK( screen.shadow_cascades != shader::invalid_index );
    CHECK( screen.shadow_map != shader::invalid_index );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( reflections_fixture, "ne.reflections: 半分の大きさでトレースし、時間・空間のノイズ除去の後、元の大きさで ne.lighting に渡す" )
{
    enable_raytracing();
    const auto pipeline = create_pipeline( reflections_pipeline );
    REQUIRE( pipeline );
    make_static();
    render( *pipeline );

    const auto trace = fake.last_constants.find( "ne.reflections_rays.cs" );
    REQUIRE( trace != fake.last_constants.end() );
    REQUIRE( trace->second.size() == sizeof( shader::reflections_trace_constants ) / 4 );
    const gpu_scene::draw_tables tables = gpu.tables();
    CHECK( trace->second[ 0 ] >= 2000 );   // 偽の rhi の TLAS の番号
    CHECK( trace->second[ 1 ] == device->bindless_index( tables.instances ) );
    CHECK( trace->second[ 9 ] == 160 );   // width
    CHECK( trace->second[ 10 ] == 90 );    // height
    CHECK( fake.has( "dispatch 20 12 1" ) );   // トレースとノイズ除去(8x8)
    CHECK( fake.has( "dispatch 40 23 1" ) );   // 元の大きさへ

    const shader::reflections_trace_frame traced = last_frame<shader::reflections_trace_frame>( fake, "ne.reflections_rays.cs" );
    const shader::reflections_frame& frame = traced.frame;
    CHECK( frame.scale == 2 );
    CHECK( frame.full_width == 320 );
    CHECK( frame.full_height == 180 );
    CHECK( frame.max_roughness == doctest::Approx( 0.5f ) );
    CHECK( frame.fade == doctest::Approx( 0.1f ) );
    CHECK( frame.shadow_rays == 1 );
    CHECK( traced.lighting.light_probes == shader::invalid_index );   // ライトプローブが無い
    CHECK( traced.screen.pyramid == shader::invalid_index );          // 既定は raytrace: 画面内を探さない
    CHECK_FALSE( fake.last_constants.contains( "ne.depth_pyramid.cs" ) );
    CHECK_FALSE( fake.last_constants.contains( "ne.reflections_trace.cs" ) );
    // ノイズ除去の段はフレームの定数だけ(当たった面の光は送らない)
    CHECK( last_frame<shader::reflections_frame>( fake, "ne.reflections_upsample.cs" ).full_width == 320 );

    CHECK( fake.last_constants.contains( "ne.reflections_temporal.cs" ) );
    const auto spatial = fake.last_constants.find( "ne.reflections_spatial.cs" );
    REQUIRE( spatial != fake.last_constants.end() );
    REQUIRE( spatial->second.size() == sizeof( shader::reflections_spatial_constants ) / 4 );
    CHECK( spatial->second[ 4 ] == 2 );   // 2 回目は 2 おき
    const auto upsample = fake.last_constants.find( "ne.reflections_upsample.cs" );
    REQUIRE( upsample != fake.last_constants.end() );
    REQUIRE( upsample->second.size() == sizeof( shader::reflections_upsample_constants ) / 4 );
    CHECK( upsample->second[ 7 ] == 1 );   // 入力の a は履歴の長さ
    CHECK( lighting_reflection() != shader::invalid_index );
    CHECK( fake.errors.empty() );

    // 2 フレーム目は履歴を読む
    render( *pipeline );
    const auto temporal = fake.last_constants.find( "ne.reflections_temporal.cs" );
    REQUIRE( temporal != fake.last_constants.end() );
    REQUIRE( temporal->second.size() == sizeof( shader::reflections_temporal_constants ) / 4 );
    CHECK( temporal->second[ 2 ] != shader::invalid_index );   // history
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( reflections_fixture, "ne.reflections: パラメータ(元の大きさ・時間方向なし・空間方向なし・影のレイなし)" )
{
    enable_raytracing();
    const auto pipeline = create_pipeline( reflections_pipeline );
    REQUIRE( pipeline );
    make_static();
    REQUIRE( pipeline->set_parameter( "reflections", "resolution", "full" ) );
    REQUIRE( pipeline->set_parameter( "reflections", "temporal", "false" ) );
    REQUIRE( pipeline->set_parameter( "reflections", "spatial_passes", "0" ) );
    REQUIRE( pipeline->set_parameter( "reflections", "shadow_rays", "false" ) );
    REQUIRE( pipeline->set_parameter( "reflections", "max_roughness", "0.3" ) );
    render( *pipeline );
    const auto trace = fake.last_constants.find( "ne.reflections_rays.cs" );
    REQUIRE( trace != fake.last_constants.end() );
    CHECK( trace->second[ 9 ] == 320 );
    CHECK( trace->second[ 10 ] == 180 );
    const shader::reflections_frame frame = last_frame<shader::reflections_trace_frame>( fake, "ne.reflections_rays.cs" ).frame;
    CHECK( frame.scale == 1 );
    CHECK( frame.sub_pixel == shader::uint2( 0, 0 ) );
    CHECK( frame.shadow_rays == 0 );
    CHECK( frame.max_roughness == doctest::Approx( 0.3f ) );
    CHECK_FALSE( fake.last_constants.contains( "ne.reflections_temporal.cs" ) );
    CHECK_FALSE( fake.last_constants.contains( "ne.reflections_spatial.cs" ) );
    REQUIRE( fake.last_constants.contains( "ne.reflections_upsample.cs" ) );
    CHECK( fake.last_constants.at( "ne.reflections_upsample.cs" )[ 7 ] == 0 );   // 時間方向なし: a は当たった距離
    CHECK( lighting_reflection() != shader::invalid_index );
    CHECK( fake.errors.empty() );
}

TEST_CASE( "ne.reflections: after_opaque だけに置ける" )
{
    CHECK( builtin::reflections.phases == render_phase_set{ render_phase::after_opaque } );
    CHECK( builtin::reflections.phases.contains( render_phase::after_opaque ) );
    CHECK_FALSE( builtin::reflections.phases.contains( render_phase::lighting ) );
}

TEST_CASE_FIXTURE( reflections_fixture, "ne.debug.reflections: 読むスロットがあるときだけ描き、mode で結果と途中を切り替える" )
{
    constexpr std::string_view description = R"(
prepare      scene_upload ne.scene_upload
prepare      raytracing   ne.scene_raytracing
opaque       opaque       ne.gbuffer
after_opaque reflections  ne.reflections
lighting     lighting     ne.lighting
post_process debug_view   ne.debug.reflections
output       output       ne.output
)";
    const auto pipeline = create_pipeline( R"(
prepare      scene_upload ne.scene_upload
opaque       opaque       ne.gbuffer
lighting     lighting     ne.lighting
post_process debug_view   ne.debug.reflections
output       output       ne.output
)" );
    REQUIRE( pipeline );
    render( *pipeline );
    CHECK_FALSE( fake.last_constants.contains( "ne.debug_reflections.cs" ) );   // ne.reflections が無い

    enable_raytracing();
    const auto traced = create_pipeline( description );
    REQUIRE( traced );
    make_static();
    render( *traced );
    const auto shown = fake.last_constants.find( "ne.debug_reflections.cs" );
    REQUIRE( shown != fake.last_constants.end() );
    REQUIRE( shown->second.size() == sizeof( shader::reflections_debug_constants ) / 4 );
    CHECK( shown->second[ 3 ] == shader::reflections_debug_final );
    const u32 final_source = shown->second[ 0 ];
    CHECK( fake.errors.empty() );

    // 途中のテクスチャ(トレース・時間方向)を読む表示
    for( const auto& [ name, mode ] : { std::pair{ "raw", shader::reflections_debug_raw },
                                        std::pair{ "temporal", shader::reflections_debug_temporal },
                                        std::pair{ "hit_distance", shader::reflections_debug_hit_distance },
                                        std::pair{ "history", shader::reflections_debug_history },
                                        std::pair{ "source", shader::reflections_debug_source },
                                        std::pair{ "weight", shader::reflections_debug_weight } } )
    {
        CAPTURE( name );
        REQUIRE( traced->set_parameter( "debug_view", "mode", name ) );
        render( *traced );
        const auto drawn = fake.last_constants.find( "ne.debug_reflections.cs" );
        REQUIRE( drawn != fake.last_constants.end() );
        CHECK( drawn->second[ 3 ] == mode );
        if( mode == shader::reflections_debug_weight )
        {
            CHECK( drawn->second[ 0 ] == final_source );   // weight は specular_reflection
        }
        else
        {
            CHECK( drawn->second[ 0 ] != final_source );
        }
        CHECK( fake.errors.empty() );
    }
}

TEST_CASE_FIXTURE( reflections_fixture, "ne.debug.reflections: 時間方向が無ければ temporal / history は描かない" )
{
    enable_raytracing();
    const auto pipeline = create_pipeline( R"(
prepare      scene_upload ne.scene_upload
prepare      raytracing   ne.scene_raytracing
opaque       opaque       ne.gbuffer
after_opaque reflections  ne.reflections temporal=false
lighting     lighting     ne.lighting
post_process debug_view   ne.debug.reflections mode=history
output       output       ne.output
)" );
    REQUIRE( pipeline );
    make_static();
    render( *pipeline );
    CHECK_FALSE( fake.last_constants.contains( "ne.debug_reflections.cs" ) );
    REQUIRE( pipeline->set_parameter( "debug_view", "mode", "raw" ) );
    render( *pipeline );
    CHECK( fake.last_constants.contains( "ne.debug_reflections.cs" ) );
    CHECK( fake.errors.empty() );
}

TEST_CASE( "shader::reflections_frame / lighting_frame: 並び" )
{
    CHECK( offsetof( shader::reflections_frame, max_roughness ) == 16 );
    CHECK( offsetof( shader::reflections_frame, history_limit ) == 32 );
    CHECK( offsetof( shader::reflections_trace_frame, lighting ) == 48 );
    CHECK( offsetof( shader::lighting_frame, specular_reflection ) == 12 );
    CHECK( offsetof( shader::reflections_trace_constants, gbuffer_b ) == 24 );
    CHECK( offsetof( shader::reflections_trace_frame, screen ) == 272 );
    CHECK( offsetof( shader::reflections_screen, thickness ) == 32 );
    CHECK( offsetof( shader::reflections_screen, previous_source ) == 36 );
}

namespace
{
    // CPU の深度の段(level 0 と、ピラミッドと同じ作り方の level 1〜)。march() に渡す
    struct cpu_depth_levels
    {
        std::vector<std::vector<float>> values;
        std::vector<shader::uint2> sizes;

        cpu_depth_levels( u32 width, u32 height, float ( *depth_at )( u32, u32 ) )
        {
            sizes.push_back( { width, height } );
            values.emplace_back( std::size_t( width ) * height );
            for( u32 y = 0; y < height; ++y )
            {
                for( u32 x = 0; x < width; ++x )
                {
                    values[ 0 ][ std::size_t( y ) * width + x ] = depth_at( x, y );
                }
            }
            const u32 count = shader::screen_trace::pyramid_levels( width, height );
            for( u32 level = 1; level <= count; ++level )
            {
                const shader::uint2 above = sizes.back();
                const shader::uint2 size{ shader::screen_trace::level_size( width, level ), shader::screen_trace::level_size( height, level ) };
                std::vector<float> cells( std::size_t( size.x ) * size.y );
                for( u32 y = 0; y < size.y; ++y )
                {
                    for( u32 x = 0; x < size.x; ++x )
                    {
                        float nearest = 0.0f;
                        for( u32 i = 0; i < 4; ++i )
                        {
                            const u32 sx = std::min( x * 2 + ( i & 1u ), above.x - 1 );
                            const u32 sy = std::min( y * 2 + ( i >> 1u ), above.y - 1 );
                            nearest = std::max( nearest, values.back()[ std::size_t( sy ) * above.x + sx ] );
                        }
                        cells[ std::size_t( y ) * size.x + x ] = nearest;
                    }
                }
                values.push_back( std::move( cells ) );
                sizes.push_back( size );
            }
        }

        float load( int level, shader::float2 cell ) const
        {
            const shader::uint2 size = sizes[ std::size_t( level ) ];
            const u32 x = std::min( static_cast<u32>( cell.x ), size.x - 1 );
            const u32 y = std::min( static_cast<u32>( cell.y ), size.y - 1 );
            return values[ std::size_t( level ) ][ std::size_t( y ) * size.x + x ];
        }

        int top() const { return static_cast<int>( sizes.size() ) - 1; }

        bool give_up() const { return false; }
    };

    float flat_depth( u32, u32 ) { return 0.5f; }
}

TEST_CASE( "screen_trace: 段の大きさと数(ceil で半分、8 段まで)" )
{
    CHECK( shader::screen_trace::level_size( 320, 0 ) == 320 );
    CHECK( shader::screen_trace::level_size( 320, 1 ) == 160 );
    CHECK( shader::screen_trace::level_size( 180, 4 ) == 12 );
    CHECK( shader::screen_trace::level_size( 5, 1 ) == 3 );
    CHECK( shader::screen_trace::pyramid_levels( 1, 1 ) == 0 );
    CHECK( shader::screen_trace::pyramid_levels( 2, 1 ) == 1 );
    CHECK( shader::screen_trace::pyramid_levels( 5, 3 ) == 3 );   // 5 → 3 → 2 → 1
    CHECK( shader::screen_trace::pyramid_levels( 320, 180 ) == 8 );
    CHECK( shader::screen_trace::pyramid_levels( 4096, 4096 ) == shader::screen_trace::max_pyramid_levels );
}

TEST_CASE( "screen_trace::march: 遠ざかるレイは面の深度で止まり、届かなければ画面の外で外れる" )
{
    const cpu_depth_levels depth( 512, 512, &flat_depth );
    const shader::float2 size( 512.0f, 512.0f );

    // 深度 0.9 から遠ざかり、x = 0.5 で面(0.5)に届く。230 ピクセル先を、段を上り下りして 48 回以内で見つける
    const shader::float3 origin( 0.05f, 0.5f, 0.9f );
    const shader::float3 direction( 0.9f, 0.0f, -0.8f );
    const shader::screen_trace::march_hit found = shader::screen_trace::march( depth, origin, direction, size, depth.top(), 48 );
    CHECK( found.hit );
    CHECK( found.position.x == doctest::Approx( 0.5f ).epsilon( 0.01 ) );
    CHECK( found.position.z == doctest::Approx( 0.5f ).epsilon( 0.01 ) );

    // 面まで届かずに画面の右へ出る
    const shader::screen_trace::march_hit missed =
        shader::screen_trace::march( depth, origin, shader::float3( 1.0f, 0.0f, -0.2f ), size, depth.top(), 48 );
    CHECK_FALSE( missed.hit );

    // 近づくレイは面の平面に届かない
    const shader::screen_trace::march_hit toward =
        shader::screen_trace::march( depth, origin, shader::float3( 0.5f, 0.3f, 0.05f ), size, depth.top(), 48 );
    CHECK_FALSE( toward.hit );

    // 始めから面の後ろ(深度が面より奥)なら、次のピクセルで当たる
    const shader::screen_trace::march_hit behind =
        shader::screen_trace::march( depth, shader::float3( 0.25f, 0.25f, 0.4f ), direction, size, depth.top(), 48 );
    CHECK( behind.hit );
    CHECK( behind.position.x == doctest::Approx( 0.25f ).epsilon( 0.02 ) );
}

TEST_CASE( "screen_trace::hit_confidence: 厚みと画面の端で下げる" )
{
    const shader::float2 center( 0.5f, 0.5f );
    CHECK( shader::screen_trace::hit_confidence( 0.0f, 0.1f, center, 0.05f ) == doctest::Approx( 1.0f ) );
    CHECK( shader::screen_trace::hit_confidence( 0.05f, 0.1f, center, 0.05f ) == doctest::Approx( 0.25f ) );
    CHECK( shader::screen_trace::hit_confidence( 0.1f, 0.1f, center, 0.05f ) == 0.0f );
    CHECK( shader::screen_trace::hit_confidence( 0.0f, 0.1f, shader::float2( 0.0f, 0.5f ), 0.05f ) == 0.0f );
    CHECK( shader::screen_trace::hit_confidence( 0.0f, 0.1f, shader::float2( 0.5f, 0.975f ), 0.05f ) == doctest::Approx( 0.5f ) );
}

TEST_CASE( "shader::reflections_sub_pixel / reflections_source_pixel: 半分の大きさは 4 フレームで 2x2 を一巡する" )
{
    std::vector<shader::uint2> seen;
    for( u32 frame = 0; frame < 4; ++frame )
    {
        const shader::uint2 p = shader::reflections_sub_pixel( frame, 2 );
        CHECK( p.x <= 1 );
        CHECK( p.y <= 1 );
        CHECK( std::ranges::find( seen, p ) == seen.end() );
        seen.push_back( p );
    }
    CHECK( shader::reflections_sub_pixel( 4, 2 ) == shader::reflections_sub_pixel( 0, 2 ) );
    CHECK( shader::reflections_sub_pixel( 3, 1 ) == shader::uint2( 0, 0 ) );

    CHECK( shader::reflections_source_pixel( { 3, 4 }, 2, { 1, 0 }, 320, 180 ) == shader::uint2( 7, 8 ) );
    CHECK( shader::reflections_source_pixel( { 160, 90 }, 2, { 1, 1 }, 321, 181 ) == shader::uint2( 320, 180 ) );   // 端は内側へ
    CHECK( shader::reflections_source_pixel( { 160, 90 }, 2, { 1, 1 }, 320, 180 ) == shader::uint2( 319, 179 ) );
}

TEST_CASE( "shader::reflections_weight: max_roughness まで 1、fade で 0 へ" )
{
    CHECK( shader::reflections_weight( 0.0f, 0.5f, 0.1f ) == doctest::Approx( 1.0f ) );
    CHECK( shader::reflections_weight( 0.5f, 0.5f, 0.1f ) == doctest::Approx( 1.0f ) );
    CHECK( shader::reflections_weight( 0.55f, 0.5f, 0.1f ) == doctest::Approx( 0.5f ) );
    CHECK( shader::reflections_weight( 0.575f, 0.5f, 0.1f ) == doctest::Approx( 0.15625f ) );   // smoothstep(端でなめらか)
    CHECK( shader::reflections_weight( 0.525f, 0.5f, 0.1f ) == doctest::Approx( 0.84375f ) );
    CHECK( shader::reflections_weight( 0.6f, 0.5f, 0.1f ) == doctest::Approx( 0.0f ) );
    CHECK( shader::reflections_weight( 0.9f, 0.5f, 0.1f ) == doctest::Approx( 0.0f ) );
    CHECK( shader::reflections_weight( 0.5f, 0.5f, 0.0f ) == doctest::Approx( 1.0f ) );   // fade 0 は段差
    CHECK( shader::reflections_weight( 0.51f, 0.5f, 0.0f ) == doctest::Approx( 0.0f ) );
}

TEST_CASE( "sampling::sample_ggx_visible: 見える微小面の法線は表を向き、滑らかなら面の法線" )
{
    namespace sampling = shader::sampling;
    const glm::vec3 smooth = sampling::sample_ggx_visible( glm::normalize( glm::vec3( 0.3f, 0.0f, 1.0f ) ), 1e-4f, { 0.7f, 0.3f } );
    CHECK( smooth.z == doctest::Approx( 1.0f ).epsilon( 1e-3 ) );
    const glm::vec3 v = glm::normalize( glm::vec3( 0.5f, -0.2f, 0.8f ) );
    float mean_z = 0.0f;
    for( u32 i = 0; i < 64; ++i )
    {
        const glm::vec3 h = sampling::sample_ggx_visible( v, 0.4f, sampling::hammersley( i, 64 ) );
        CHECK( glm::length( h ) == doctest::Approx( 1.0f ) );
        CHECK( h.z > 0.0f );
        CHECK( glm::dot( v, h ) > 0.0f );   // 見える面だけ
        mean_z += h.z / 64.0f;
    }
    // 粗いほど法線は散らばる
    float rough_z = 0.0f;
    for( u32 i = 0; i < 64; ++i )
    {
        rough_z += sampling::sample_ggx_visible( v, 0.9f, sampling::hammersley( i, 64 ) ).z / 64.0f;
    }
    CHECK( rough_z < mean_z );
}

TEST_CASE( "shader::reflections_present / reflections_virtual_prior" )
{
    CHECK_FALSE( shader::reflections_present( shader::reflections_empty ) );
    CHECK_FALSE( shader::reflections_present( 0.0f ) );
    CHECK( shader::reflections_present( 1e-4f ) );   // 当たった距離・履歴の長さ
    CHECK( shader::reflections_virtual_prior( 0.0f ) == doctest::Approx( 1.0f ) );
    CHECK( shader::reflections_virtual_prior( 0.25f ) == doctest::Approx( 0.5f ) );
    CHECK( shader::reflections_virtual_prior( 0.8f ) == doctest::Approx( 0.0f ) );
}

TEST_CASE( "sampling::r2: [0, 1)² の R2 列" )
{
    namespace sampling = shader::sampling;
    CHECK( sampling::r2( 0 ).x == doctest::Approx( 0.5f ) );
    CHECK( sampling::r2( 0 ).y == doctest::Approx( 0.5f ) );
    CHECK( sampling::r2( 1 ).x == doctest::Approx( 0.2548776662f ) );
    CHECK( sampling::r2( 1 ).y == doctest::Approx( 0.0698402910f ) );
    for( u32 i = 0; i < 100; ++i )
    {
        const glm::vec2 p = sampling::r2( i );
        CHECK( p.x >= 0.0f );
        CHECK( p.x < 1.0f );
        CHECK( p.y >= 0.0f );
        CHECK( p.y < 1.0f );
    }
}

TEST_CASE( "shader::reflections_history_confidence: 粗い面は履歴が重なるまで下げ、鏡はいつも 1" )
{
    CHECK( shader::reflections_history_confidence( 1.0f, 0.0f, 4.0f ) == doctest::Approx( 1.0f ) );    // 鏡
    CHECK( shader::reflections_history_confidence( 1.0f, 1.0f, 4.0f ) == doctest::Approx( 0.25f ) );   // 一番粗い面の 1 フレーム目
    CHECK( shader::reflections_history_confidence( 2.0f, 0.5f, 4.0f ) == doctest::Approx( 0.75f ) );
    CHECK( shader::reflections_history_confidence( 4.0f, 1.0f, 4.0f ) == doctest::Approx( 1.0f ) );
    CHECK( shader::reflections_history_confidence( 16.0f, 1.0f, 4.0f ) == doctest::Approx( 1.0f ) );
}
