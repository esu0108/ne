// ビューごとの共通の定数(b2。render::make_view_constants() と shader::view_constants)

#include "renderer_fixture.h"

#include "ne/core/math.h"
#include "ne/render/view_constants.h"

#include "interop/atmosphere_passes.h"
#include "interop/debug_draw.h"
#include "interop/environment_background.h"
#include "interop/forward.h"
#include "interop/gbuffer.h"
#include "interop/gtao.h"
#include "interop/light_clusters.h"
#include "interop/lighting.h"
#include "interop/material_preview.h"
#include "interop/mesh_preview.h"
#include "interop/motion_blur.h"
#include "interop/outline.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <span>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

namespace
{
    bool near_vec( const glm::vec4& a, const glm::vec4& b, float tolerance = 1e-3f )
    {
        return glm::all( glm::lessThan( glm::abs( a - b ), glm::vec4( tolerance ) ) );
    }

    shader::view_constants view_constants_of( const std::vector<std::byte>& bytes )
    {
        shader::view_constants constants{};
        REQUIRE( bytes.size() == sizeof( constants ) );
        std::memcpy( &constants, bytes.data(), sizeof( constants ) );
        return constants;
    }

    bool same_bytes( const std::vector<std::byte>& bytes, const shader::view_constants& expected )
    {
        return bytes.size() == sizeof( expected ) && std::memcmp( bytes.data(), &expected, sizeof( expected ) ) == 0;
    }

    // haystack の中に needle のバイト列があるか(機能の定数にビューの値が写されていないことを調べる)
    template <class T>
    bool contains_value( std::span<const std::byte> haystack, const T& needle )
    {
        const std::span<const std::byte> bytes( reinterpret_cast<const std::byte*>( &needle ), sizeof( needle ) );
        return std::ranges::search( haystack, bytes ).begin() != haystack.end();
    }

    // 全部の機能のパイプラインを使う(compute・描画、async compute の GTAO を含む)
    constexpr std::string_view all_view_features = R"(
prepare      scene_upload ne.scene_upload
opaque       opaque       ne.gbuffer
after_opaque gtao         ne.gtao
after_opaque shadows      ne.directional_shadows
after_opaque clusters     ne.light_clusters
lighting     lighting     ne.lighting
after_lighting taa        ne.taa
after_lighting background ne.environment_background
post_process blur         ne.motion_blur
post_process bloom        ne.bloom
post_process exposure     ne.exposure
output       tonemap      ne.tonemap
output       debug_draw   ne.debug_draw
output       output       ne.output
)";
}

TEST_CASE( "render::make_view_constants: カメラ・ジッター・前のフレーム・時間・大きさから作る" )
{
    render_view view;
    view.width = 640;
    view.height = 360;
    const glm::mat4 projection = math::perspective_reversed_z( glm::radians( 60.0f ), 16.0f / 9.0f, 0.25f );
    view.previous_camera = render_camera::from( glm::lookAt( glm::vec3( 0, 2, 9 ), glm::vec3( 0 ), glm::vec3( 0, 1, 0 ) ), projection );
    view.camera = render_camera::from( glm::lookAt( glm::vec3( 1, 2, 8 ), glm::vec3( 0 ), glm::vec3( 0, 1, 0 ) ), projection );
    view.camera.set_jitter( glm::vec2( 0.25f, -0.375f ), view.width, view.height );
    view.frame_index = ( u64( 1 ) << 32 ) + 7;
    view.time = 12.5f;
    view.delta_time = 1.0f / 30.0f;

    const shader::view_constants c = make_view_constants( view );
    CHECK( c.view == view.camera.view );
    CHECK( c.view_projection == view.camera.view_projection );
    CHECK( c.unjittered_view_projection == view.camera.unjittered_view_projection );
    CHECK( c.previous_view_projection == view.previous_camera.unjittered_view_projection );
    CHECK( c.camera_position == view.camera.position );
    CHECK( c.near_plane == doctest::Approx( 0.25f ) );
    CHECK( c.frame_index == 7u );   // 下位 32bit
    CHECK( c.time == 12.5f );
    CHECK( c.delta_time == doctest::Approx( 1.0f / 30.0f ) );
    CHECK( c.viewport_size == glm::vec2( 640.0f, 360.0f ) );
    CHECK( c.jitter == glm::vec2( 0.25f, -0.375f ) );
    CHECK( c.projection_scale == glm::vec2( projection[ 0 ][ 0 ], projection[ 1 ][ 1 ] ) );
    CHECK( c.pixel_spread == doctest::Approx( 2.0f * std::tan( glm::radians( 30.0f ) ) / 360.0f ) );

    // 向き: ビュー空間の +X・+Y・-Z をワールドにしたもの
    const glm::mat4 inverse_view = glm::inverse( view.camera.view );
    CHECK( near_vec( glm::vec4( c.camera_right, 0 ), inverse_view * glm::vec4( 1, 0, 0, 0 ) ) );
    CHECK( near_vec( glm::vec4( c.camera_up, 0 ), inverse_view * glm::vec4( 0, 1, 0, 0 ) ) );
    CHECK( near_vec( glm::vec4( c.camera_forward, 0 ), inverse_view * glm::vec4( 0, 0, -1, 0 ) ) );

    // 逆行列と前のフレームへのコピー: ワールドの点をこのフレームの NDC にしてから戻す
    const glm::vec4 world( 0.5f, 0.25f, -1.0f, 1.0f );
    const glm::vec4 previous_clip = view.previous_camera.unjittered_view_projection * world;
    const auto ndc_of = []( const glm::vec4& clip ) { return glm::vec4( glm::vec3( clip ) / clip.w, 1.0f ); };
    const glm::vec4 jittered_ndc = ndc_of( c.view_projection * world );
    const glm::vec4 unjittered_ndc = ndc_of( c.unjittered_view_projection * world );
    const glm::vec4 back = c.inverse_view_projection * jittered_ndc;
    CHECK( near_vec( back / back.w, world ) );
    const glm::vec4 back_unjittered = c.inverse_unjittered_view_projection * unjittered_ndc;
    CHECK( near_vec( back_unjittered / back_unjittered.w, world ) );
    CHECK( near_vec( ndc_of( c.reproject * jittered_ndc ), ndc_of( previous_clip ) ) );
    CHECK( near_vec( ndc_of( c.unjittered_reproject * unjittered_ndc ), ndc_of( previous_clip ) ) );
}

TEST_CASE_FIXTURE( renderer_fixture, "renderer: ビューの定数をビューごとに 1 回作り、全部の機能が同じ値(ジッター・前のフレームの行列も)を読む" )
{
    const auto pipeline = create_pipeline( all_view_features );
    std::vector<render_view> views;
    pipeline->set( render_phase::output, "recorder", std::make_unique<view_recorder>( views, fake ) );
    debug.depth_tested.push_back( { glm::vec3( 0 ), 0xFFFFFFFFu, 1.0f } );
    debug.depth_tested.push_back( { glm::vec3( 1 ), 0xFFFFFFFFu, 1.0f } );
    lights.push_back( { .position = glm::vec3( 1, 1, -4 ) } );   // ne.light_clusters が分ける
    render( *pipeline, glm::vec3( 0, 5, 10 ) );
    const u64 sets_before = fake.view_constant_sets;
    const u64 bytes_before = fake.view_constant_bytes;
    render( *pipeline, glm::vec3( 2, 4, 9 ) );   // カメラが動く: 前のフレームの行列が今と違う

    REQUIRE( views.size() == 2 );
    const render_view& view = views.back();
    REQUIRE( view.camera.jitter != glm::vec2( 0.0f ) );   // ne.taa のジッター
    REQUIRE( view.previous_camera.unjittered_view_projection != view.camera.unjittered_view_projection );
    const shader::view_constants expected = make_view_constants( view );

    // コピーするのは 1 回。graphics キューと async compute(GTAO)の compute キューに 1 回ずつ置く
    CHECK( fake.view_constant_bytes - bytes_before == sizeof( shader::view_constants ) );
    CHECK( fake.view_constant_sets - sets_before == 2 );

    // 描画と compute のどちらのパイプラインも、置いたときに同じビューの値が置いてあった
    const std::vector<std::string> used = { "ne.gbuffer_depth",      "ne.gbuffer",        "ne.gtao_main.cs", "ne.light_cull.cs",
                                            "ne.lighting.cs",        "ne.taa.cs",         "ne.motion_blur_tiles.cs",
                                            "ne.motion_blur_gather.cs", "ne.tonemap.cs",  "ne.debug_draw" };
    const auto by_pipeline = fake.view_constants_by_pipeline();
    for( const std::string& name : used )
    {
        const auto found = by_pipeline.find( name );
        REQUIRE_MESSAGE( found != by_pipeline.end(), name );
        CHECK_MESSAGE( same_bytes( found->second, expected ), name );
    }
    for( const auto& [ name, bytes ] : by_pipeline )
    {
        CHECK_MESSAGE( same_bytes( bytes, expected ), name );
    }
    const shader::view_constants sent = view_constants_of( by_pipeline.at( "ne.taa.cs" ) );
    CHECK( sent.jitter == view.camera.jitter );
    CHECK( sent.previous_view_projection == view.previous_camera.unjittered_view_projection );
}

TEST_CASE_FIXTURE( renderer_fixture, "renderer: async compute を使わなければビューの定数は 1 回だけ送る" )
{
    const auto pipeline = create_pipeline( all_view_features );
    frame_renderer.set_async_compute( false );
    render( *pipeline );
    const u64 sets_before = fake.view_constant_sets;
    const u64 bytes_before = fake.view_constant_bytes;
    render( *pipeline );
    CHECK( fake.view_constant_sets - sets_before == 1 );
    CHECK( fake.view_constant_bytes - bytes_before == sizeof( shader::view_constants ) );
}

TEST_CASE_FIXTURE( renderer_fixture, "各機能の定数(b0・b1)にビューの行列・カメラの位置はもう写されていない" )
{
    const auto pipeline = create_pipeline( all_view_features );
    std::vector<render_view> views;
    pipeline->set( render_phase::output, "recorder", std::make_unique<view_recorder>( views, fake ) );
    debug.depth_tested.push_back( { glm::vec3( 0 ), 0xFFFFFFFFu, 1.0f } );
    debug.depth_tested.push_back( { glm::vec3( 1 ), 0xFFFFFFFFu, 1.0f } );
    lights.push_back( { .position = glm::vec3( 1, 1, -4 ) } );
    render( *pipeline, glm::vec3( 0, 5, 10 ) );
    render( *pipeline, glm::vec3( 2, 4, 9 ) );
    REQUIRE( views.size() == 2 );
    const shader::view_constants v = make_view_constants( views.back() );
    REQUIRE( !fake.last_constant_buffers.empty() );

    const auto check_absent = [ & ]( const std::string& name, std::span<const std::byte> bytes ) {
        CHECK_MESSAGE( !contains_value( bytes, v.view ), name );
        CHECK_MESSAGE( !contains_value( bytes, v.view_projection ), name );
        CHECK_MESSAGE( !contains_value( bytes, v.inverse_view_projection ), name );
        CHECK_MESSAGE( !contains_value( bytes, v.unjittered_view_projection ), name );
        CHECK_MESSAGE( !contains_value( bytes, v.inverse_unjittered_view_projection ), name );
        CHECK_MESSAGE( !contains_value( bytes, v.previous_view_projection ), name );
        CHECK_MESSAGE( !contains_value( bytes, v.reproject ), name );
        CHECK_MESSAGE( !contains_value( bytes, v.unjittered_reproject ), name );
        CHECK_MESSAGE( !contains_value( bytes, v.camera_position ), name );
        CHECK_MESSAGE( !contains_value( bytes, v.camera_forward ), name );
    };
    // GPU のカリングの視点(shader::cull_views)は、影の視点と一緒に並べる視点ごとの値なので、LOD の基準のカメラの位置を持つ
    // (b1 はパイプラインを替えても残るので、続けて置いた compute のパイプラインにも同じ値が見える)
    const std::vector<std::byte>& cull_views = fake.last_constant_buffers.at( "ne.instance_cull.cs" );
    for( const auto& [ name, bytes ] : fake.last_constant_buffers )
    {
        if( bytes != cull_views )
        {
            check_absent( name, bytes );
        }
    }
    for( const auto& [ name, values ] : fake.last_constants )
    {
        check_absent( name, std::as_bytes( std::span( values ) ) );
    }
}

TEST_CASE( "機能の定数の構造体はビューの値を持たない(大きさ)" )
{
    // 行列・カメラ・フレーム番号などは view_constants にあり、機能の定数には入れない
    CHECK( sizeof( shader::gbuffer_frame ) == 16 );
    CHECK( sizeof( shader::forward_frame ) == 32 + sizeof( shader::environment_light ) );
    CHECK( sizeof( shader::lighting_frame ) == 32 + sizeof( shader::environment_light ) );
    CHECK( sizeof( shader::environment_background_frame ) == 16 );
    CHECK( sizeof( shader::atmosphere_frame ) == sizeof( shader::atmosphere::parameters ) + 64 );
    CHECK( sizeof( shader::gtao_frame ) == 76 );
    CHECK( sizeof( shader::debug_draw_constants ) == 12 );
    CHECK( sizeof( shader::light_cull_constants ) == 4 );
    CHECK( sizeof( shader::motion_blur_constants ) == 52 );
    CHECK( sizeof( shader::outline_mask_frame ) == 76 );
    CHECK( sizeof( shader::material_preview_frame ) == 32 + sizeof( shader::environment_light ) + sizeof( shader::material ) );
}

TEST_CASE( "make_view_constants: ピクセルへの向き(ray_*)で戻した位置は、ジッター込みの逆行列で戻した位置と同じ" )
{
    render_view view;
    view.camera = render_camera::from( glm::lookAt( glm::vec3( 3, 2, 5 ), glm::vec3( 0, 1, 0 ), glm::vec3( 0, 1, 0 ) ),
                                       math::perspective_reversed_z( glm::radians( 70.0f ), 16.0f / 9.0f, 0.1f ) );
    view.camera.set_jitter( { 0.37f, -0.21f }, 320, 180 );
    view.width = 320;
    view.height = 180;
    const shader::view_constants v = make_view_constants( view );
    for( const glm::vec3 ndc : { glm::vec3( 0.0f, 0.0f, 0.5f ), glm::vec3( -0.8f, 0.6f, 0.01f ), glm::vec3( 0.9f, -0.95f, 0.002f ),
                                 glm::vec3( 0.3f, 0.2f, 0.9f ) } )
    {
        CAPTURE( ndc );
        const glm::vec4 h = v.inverse_view_projection * glm::vec4( ndc, 1.0f );
        const glm::vec3 expected = glm::vec3( h ) / h.w;
        const float view_depth = v.near_plane / ndc.z;   // 距離 = near_plane ÷ 深度
        const glm::vec3 direction = shader::view_ray( v, glm::vec2( ndc ) );
        CHECK( glm::dot( direction, v.camera_forward ) == doctest::Approx( 1.0f ).epsilon( 1e-4 ) );
        const glm::vec3 got = v.camera_position + direction * view_depth;
        CHECK( glm::length( got - expected ) <= 1e-4f * std::max( view_depth, 1.0f ) );
    }
}

TEST_CASE( "make_view_constants: 原点から数 km 離れても、ピクセルへの向きは 1 ピクセルの 1/100 までしかずれない(ジッターなしの向きも)" )
{
    // 近い面(0.5 m)の点からカメラの位置を引いて求めると、float の刻みで横へ数ピクセルずれ、わずかに動くたびにずれ方が変わる
    constexpr u32 width = 2560;
    constexpr u32 height = 1369;
    const glm::vec2 half_size = glm::vec2( width, height ) * 0.5f;
    float worst = 0.0f;
    float worst_unjittered = 0.0f;
    for( u32 frame = 0; frame < 64; ++frame )
    {
        const glm::vec3 eye = glm::vec3( 1216.3f, 92.0f, 4834.7f ) + glm::vec3( 0.0007f, 0.0003f, 0.0005f ) * float( frame );
        const glm::mat4 view_matrix = glm::lookAt( eye, eye + glm::vec3( 0.86f, -0.43f, -0.27f ), glm::vec3( 0, 1, 0 ) );
        render_view view;
        view.camera = render_camera::from( view_matrix, math::perspective_reversed_z( glm::radians( 50.0f ), float( width ) / float( height ), 0.5f ) );
        view.camera.set_jitter( { 0.37f, -0.21f }, width, height );
        view.width = width;
        view.height = height;
        const shader::view_constants v = make_view_constants( view );
        const auto error = [ & ]( const glm::vec3& direction, const glm::mat4& projection, const glm::vec2& ndc ) {
            const glm::vec3 local = glm::mat3( view_matrix ) * direction;   // 回転だけ
            const glm::vec4 clip = projection * glm::vec4( local, 1.0f );
            return glm::length( ( glm::vec2( clip ) / clip.w - ndc ) * half_size );
        };
        for( const glm::vec2 ndc : { glm::vec2( 0.0f ), glm::vec2( -0.8f, 0.6f ), glm::vec2( 0.9f, -0.95f ) } )
        {
            worst = std::max( worst, error( shader::view_ray( v, ndc ), view.camera.projection, ndc ) );
            worst_unjittered = std::max( worst_unjittered, error( shader::unjittered_view_ray( v, ndc ), view.camera.unjittered_projection, ndc ) );
        }
    }
    MESSAGE( "向きのずれ(ピクセル): " << worst << "、ジッターなし " << worst_unjittered );
    CHECK( worst < 0.01f );
    CHECK( worst_unjittered < 0.01f );
}
