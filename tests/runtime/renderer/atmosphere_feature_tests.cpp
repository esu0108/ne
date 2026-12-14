// ne.atmosphere: 表を作り直すときと、毎フレーム描くパス

#include "renderer_fixture.h"


#include "interop/atmosphere_passes.h"
#include "support/wait.h"

#include <chrono>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

namespace
{
    // 太陽(平行光源の進む向きの逆)
    void set_sun( directional_light& light, const glm::vec3& to_sun )
    {
        light.direction = -glm::normalize( to_sun );
    }
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.atmosphere は enabled でなければ何もせず、パラメータの大気と平行光源で表を作り、変わったものだけ作り直す" )
{
    const auto pipeline = create_pipeline( default_pipeline );
    render( *pipeline );
    render( *pipeline );   // 最初のフレームだけのパス(履歴が無いなど)の後
    const u32 plain = frame_renderer.statistics().passes;
    REQUIRE( pipeline->add( render_phase::after_lighting, "atmosphere", "ne.atmosphere" ) );
    REQUIRE( pipeline->set_parameter( "atmosphere", "enabled", "false" ) );
    set_sun( sun, glm::vec3( 0.3f, 1.0f, 0.2f ) );
    render( *pipeline );
    CHECK( frame_renderer.statistics().passes == plain );   // 描かない

    REQUIRE( pipeline->set_parameter( "atmosphere", "enabled", "true" ) );
    render( *pipeline );
    INFO( fake.dump() );
    CHECK( frame_renderer.statistics().passes == plain + 5 );   // 透過率・多重散乱・空の見え方・空気遠近・描く
    CHECK( fake.count( "dispatch 32 8 1" ) == 1 );   // 透過率 256x64 を 8x8 で
    CHECK( fake.count( "dispatch 24 14 1" ) == 1 );  // 空の見え方 192x108
    CHECK( fake.count( "dispatch 40 23 1" ) >= 1 );  // 描く 320x180

    render( *pipeline );
    CHECK( frame_renderer.statistics().passes == plain + 1 );   // 描くだけ
    render( *pipeline, glm::vec3( 10, 5, 0 ) );
    CHECK( frame_renderer.statistics().passes == plain + 1 );   // 同じ高さで動いて向きを変えても
    render( *pipeline, glm::vec3( 10, 5.005f, 0 ) );
    CHECK( frame_renderer.statistics().passes == plain + 1 );   // 10 m より小さい上下

    render( *pipeline, glm::vec3( 10, 200, 0 ) );
    CHECK( frame_renderer.statistics().passes == plain + 3 );   // 高さが変わった: 空の見え方・空気遠近・描く
    render( *pipeline, glm::vec3( 10, 200, 0 ) );
    CHECK( frame_renderer.statistics().passes == plain + 1 );

    set_sun( sun, glm::vec3( 1.0f, 0.2f, 0.0f ) );
    render( *pipeline, glm::vec3( 10, 200, 0 ) );
    CHECK( frame_renderer.statistics().passes == plain + 3 );   // 太陽の天頂角が変わった

    sun.illuminance = glm::vec3( 2.0f );
    render( *pipeline, glm::vec3( 10, 200, 0 ) );
    CHECK( frame_renderer.statistics().passes == plain + 1 );   // 照度は描くときに掛けるだけ

    REQUIRE( pipeline->set_parameter( "atmosphere", "mie_anisotropy", "0.5" ) );
    render( *pipeline, glm::vec3( 10, 200, 0 ) );
    CHECK( frame_renderer.statistics().passes == plain + 5 );   // 大気が変わった: 全部

    REQUIRE( pipeline->set_parameter( "atmosphere", "aerial_distance", "64" ) );
    render( *pipeline, glm::vec3( 10, 200, 0 ) );
    CHECK( frame_renderer.statistics().passes == plain + 3 );
    REQUIRE( pipeline->set_parameter( "atmosphere", "aerial_perspective", "false" ) );
    render( *pipeline, glm::vec3( 10, 200, 0 ) );
    CHECK( frame_renderer.statistics().passes == plain + 1 );

    frame_renderer.reset_history();   // 表の中身を捨てる
    render( *pipeline, glm::vec3( 10, 200, 0 ) );
    CHECK( frame_renderer.statistics().passes == plain + 5 );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.atmosphere の描くパスは表と scene_color・scene_depth を読み、新しい scene_color に書く。フレームの定数に太陽の円盤" )
{
    const auto pipeline = create_pipeline( default_pipeline );
    REQUIRE( pipeline->add( render_phase::after_lighting, "atmosphere", "ne.atmosphere" ) );
    set_sun( sun, glm::vec3( 0.3f, 1.0f, 0.2f ) );
    render( *pipeline );
    render( *pipeline );
    std::scoped_lock lock( fake.mutex );
    const auto frame = fake.last_constant_buffers.find( "ne.atmosphere_apply.cs" );
    REQUIRE( frame != fake.last_constant_buffers.end() );
    REQUIRE( frame->second.size() == sizeof( shader::atmosphere_frame ) );
    shader::atmosphere_frame f{};
    std::memcpy( &f, frame->second.data(), sizeof( f ) );
    CHECK( f.sun_illuminance == glm::vec3( 8.0f ) );
    CHECK( f.sun_cos_radius == doctest::Approx( std::cos( 0.004669f ) ) );
    CHECK( f.sun_disk_scale == doctest::Approx( 1.0f / ( 2.0f * shader::atmosphere::pi * ( 1.0f - std::cos( 0.004669f ) ) ) ).epsilon( 1e-3 ) );
    CHECK( f.lut_view_height == doctest::Approx( 6360.01f ) );   // 高さ 5 m のカメラ(地面のすぐ上 10 m より下は 10 m)
    CHECK( f.camera_atmosphere.y == doctest::Approx( 6360.005f ) );   // カメラの大気の座標(C++ で求めて渡す)
    CHECK( f.aerial_enabled == 1u );
}

namespace
{
    // ne.atmosphere の prepare_view() を通したビュー(太陽 to_sun、シーンの環境 scene_environment)
    render_view prepared( render_pipeline& pipeline, const glm::vec3& to_sun, const std::optional<environment_lighting>& scene_environment = std::nullopt )
    {
        render_view view;
        set_sun( view.light, to_sun );
        view.light.illuminance = glm::vec3( 8.0f );
        if( scene_environment )
        {
            view.parameters.set( *scene_environment );
        }
        pipeline.prepare_view( view );
        return view;
    }

    const gpu_environment* sky_of( const render_view& view )
    {
        const environment_lighting* lighting = view.parameters.find<environment_lighting>();
        return lighting ? lighting->lighting.environment.get() : nullptr;
    }
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.atmosphere の sky_lighting: シーンに環境が無ければ空を環境光にし(あればシーンのもの)。太陽が動けば作り直し、同じ空なら同じ GUID" )
{
    environment_assets environments{ *device, database, *jobs };
    const auto pipeline = create_pipeline( default_pipeline );   // ジョブシステム無し: その場で作る
    REQUIRE( pipeline->add( render_phase::after_lighting, "atmosphere", "ne.atmosphere" ) );

    const render_view noon = prepared( *pipeline, glm::vec3( 0.3f, 1.0f, 0.2f ) );
    const gpu_environment* sky = sky_of( noon );
    REQUIRE( sky );
    CHECK( sky->face_size == 32 );
    CHECK( sky->mip_count == 6 );
    CHECK( sky->cube_bindless != rhi::invalid_bindless_index );
    CHECK( sky->irradiance_sh[ 0 ].b > sky->irradiance_sh[ 0 ].r );   // 青い空
    CHECK_FALSE( noon.parameters.get<environment_lighting>().background );
    const guid noon_id = sky->id;

    // シーンの環境(撮った環境マップなど)があればそれが勝つ: そのままの明るさ・回転で、空には替えない
    const environment_lighting scene_environment{ .lighting = { .environment = environments.load( guid{ 0, 7 } ), .intensity = 2.0f, .rotation = 0.5f } };
    const render_view scene_view = prepared( *pipeline, glm::vec3( 0.3f, 1.0f, 0.2f ), scene_environment );
    const environment_lighting& kept = scene_view.parameters.get<environment_lighting>();
    CHECK( kept.lighting.environment.get() != sky );
    CHECK( kept.lighting.intensity == 2.0f );
    CHECK( kept.lighting.rotation == 0.5f );
    CHECK_FALSE( kept.background );
    // 背景だけのシーン(環境光の環境が無い): 環境光は空、背景はシーンのもの
    const environment_lighting background_only{ .background = environment_layer{ .environment = environments.load( guid{ 0, 7 } ), .intensity = 3.0f } };
    const render_view mixed_view = prepared( *pipeline, glm::vec3( 0.3f, 1.0f, 0.2f ), background_only );
    const environment_lighting& mixed = mixed_view.parameters.get<environment_lighting>();
    CHECK( mixed.lighting.environment.get()->id == noon_id );
    REQUIRE( mixed.background );
    CHECK( mixed.background->intensity == 3.0f );

    // 太陽が動けば作り直す。0.25 度より小さければ作り直さない
    const render_view evening = prepared( *pipeline, glm::vec3( 1.0f, 0.1f, 0.0f ) );
    const gpu_environment* low = sky_of( evening );
    REQUIRE( low );
    CHECK( low->id != noon_id );
    CHECK( low->irradiance_sh[ 0 ].b < sky->irradiance_sh[ 0 ].b );   // 夕方は暗い
    CHECK( sky_of( prepared( *pipeline, glm::vec3( 1.0f, 0.1001f, 0.0f ) ) ) == low );
    CHECK( sky_of( prepared( *pipeline, glm::vec3( 0.3f, 1.0f, 0.2f ) ) )->id == noon_id );   // 同じ空は同じ GUID

    // sky_lighting でなければ入れない
    REQUIRE( pipeline->set_parameter( "atmosphere", "sky_lighting", "false" ) );
    CHECK_FALSE( prepared( *pipeline, glm::vec3( 0.3f, 1.0f, 0.2f ) ).parameters.find<environment_lighting>() );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.atmosphere の sky_lighting: ジョブシステムがあれば、初めだけその場で作り、後はジョブで作って出来たら差し替える" )
{
    auto created = render_pipeline::create( render_pipeline_desc::parse( default_pipeline ).value(), registry, { *device, shaders.path(), jobs.get() } );
    REQUIRE( created );
    const std::unique_ptr<render_pipeline> pipeline = std::move( created ).value();
    REQUIRE( pipeline->add( render_phase::after_lighting, "atmosphere", "ne.atmosphere" ) );

    const gpu_environment* noon = sky_of( prepared( *pipeline, glm::vec3( 0.3f, 1.0f, 0.2f ) ) );
    REQUIRE( noon );
    const guid noon_id = noon->id;
    CHECK( sky_of( prepared( *pipeline, glm::vec3( 1.0f, 0.1f, 0.0f ) ) )->id == noon_id );   // 作っている間は前の空

    guid latest = noon_id;
    test::pump_until( [ & ] { return latest != noon_id; }, [ & ] {
        latest = sky_of( prepared( *pipeline, glm::vec3( 1.0f, 0.1f, 0.0f ) ) )->id;
        std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
    } );
}
