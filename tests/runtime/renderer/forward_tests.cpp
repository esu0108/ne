// ne.forward(1 パスで描いて光を求める)と、環境の背景(ne.environment_background。environment_lighting::background)、
// 機能の種類の置けるフェーズ(feature_type::phases)

#include "renderer_fixture.h"
#include "support/wait.h"

#include "ne/app/standard_pipeline.h"
#include "ne/core/log.h"

#include "interop/environment_background.h"
#include "interop/forward.h"
#include "interop/lighting.h"

#include <cstddef>
#include <cstring>
#include <mutex>
#include <numbers>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

namespace
{
    // パイプラインの名前(debug_name)で、最後に置いた定数バッファを構造体として読む
    template <class T>
    T last_frame( const test::fake_device& fake, std::string_view pipeline )
    {
        const auto found = fake.last_constant_buffers.find( pipeline );
        REQUIRE_MESSAGE( found != fake.last_constant_buffers.end(), pipeline );
        REQUIRE( found->second.size() == sizeof( T ) );
        T value;
        std::memcpy( &value, found->second.data(), sizeof( T ) );
        return value;
    }

    // 影なしの簡単な定義
    constexpr std::string_view forward_without_shadows = R"(
prepare  scene_upload ne.scene_upload
lighting forward      ne.forward
output   tonemap      ne.tonemap
output   output       ne.output
)";

    void load( environment_assets& environments, const environment_asset& environment )
    {
        test::pump_until( [ & ] { return environment.ready(); }, [ & ] { environments.update(); } );
    }
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.forward: 1 パスで描き、影があれば使う。GBuffer もライティングの compute も使わない" )
{
    const auto pipeline = create_pipeline( app::forward_pipeline );
    render( *pipeline );
    CHECK( fake.errors.empty() );

    const shader::forward_frame frame = last_frame<shader::forward_frame>( fake, "ne.forward" );
    CHECK( frame.shadow_cascades != shader::invalid_index );   // ne.directional_shadows がある
    CHECK( frame.shadow_map != shader::invalid_index );
    CHECK( frame.environment.cube == shader::invalid_index );  // 環境が無い: 半球の環境光、背景は描かない
    CHECK( frame.environment.brdf_lut != shader::invalid_index );
    CHECK( fake.last_constant_buffers.count( "ne.environment_background.cs" ) == 0 );
    CHECK( fake.last_constant_buffers.count( "ne.gbuffer" ) == 0 );
    CHECK( fake.last_constants.count( "ne.lighting.cs" ) == 0 );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.forward: 影の機能が無ければ影なしで描ける" )
{
    const auto pipeline = create_pipeline( forward_without_shadows );
    render( *pipeline );
    CHECK( fake.errors.empty() );
    const shader::forward_frame frame = last_frame<shader::forward_frame>( fake, "ne.forward" );
    CHECK( frame.shadow_cascades == shader::invalid_index );
    CHECK( frame.shadow_map == shader::invalid_index );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.environment_background: 背景が空なら環境光の環境を描き、背景の読み込み中は描かない。ne.forward は環境光だけ" )
{
    environment_assets environments{ *device, database, *jobs };
    environment_asset sky = environments.load( guid{ 0, 7 } );
    load( environments, sky );
    // 背景の環境は sky を読み終えてから頼む(先に頼むと、sky を待つ間の update() で読み終わることがあり、「読み込み中」を確認できない)。
    // update() を呼ぶまでは読み込み中のまま
    environment_asset backdrop = environments.load( guid{ 0, 9 } );
    const auto pipeline = create_pipeline( forward_without_shadows );
    REQUIRE( pipeline->add( render_phase::after_lighting, "background", "ne.environment_background" ) );

    // 背景が空: 環境光の環境を、環境光の強さ・回転で背景にも
    environment = environment_lighting{ .lighting = { .environment = sky, .intensity = 2.0f, .rotation = std::numbers::pi_v<float> / 2.0f } };
    render( *pipeline );
    CHECK( last_frame<shader::forward_frame>( fake, "ne.forward" ).environment.cube == sky.get()->cube_bindless );
    shader::environment_background_frame background = last_frame<shader::environment_background_frame>( fake, "ne.environment_background.cs" );
    CHECK( background.cube == sky.get()->cube_bindless );
    CHECK( background.intensity == doctest::Approx( 2.0f ) );
    CHECK( background.rotation.y == doctest::Approx( 1.0f ) );   // sin 90°
    CHECK( fake.count( "dispatch 40 23 1" ) >= 1 );   // 320x180 を 8x8 で

    // 背景に別の環境: 読み込み中は背景を描かない(環境光の環境に切り替えない)
    fake.last_constant_buffers.clear();
    environment->background = environment_layer{ .environment = backdrop, .intensity = 0.5f, .rotation = std::numbers::pi_v<float> };
    render( *pipeline );
    CHECK( last_frame<shader::forward_frame>( fake, "ne.forward" ).environment.cube == sky.get()->cube_bindless );
    CHECK( fake.last_constant_buffers.count( "ne.environment_background.cs" ) == 0 );

    load( environments, backdrop );
    render( *pipeline );
    const shader::forward_frame frame = last_frame<shader::forward_frame>( fake, "ne.forward" );
    CHECK( frame.environment.cube == sky.get()->cube_bindless );   // 環境光はそのまま
    CHECK( frame.environment.intensity == doctest::Approx( 2.0f ) );
    background = last_frame<shader::environment_background_frame>( fake, "ne.environment_background.cs" );
    CHECK( background.cube == backdrop.get()->cube_bindless );
    CHECK( background.intensity == doctest::Approx( 0.5f ) );
    CHECK( background.rotation.x == doctest::Approx( -1.0f ) );   // cos 180°
    CHECK( fake.errors.empty() );
    environment.reset();   // 環境の置き場より先に参照を外す
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.environment_background: 遅延ライティングの後(TAA の後でも)に置け、ne.lighting は背景を描かない" )
{
    environment_assets environments{ *device, database, *jobs };
    environment_asset sky = environments.load( guid{ 0, 7 } );
    load( environments, sky );
    const auto pipeline = create_pipeline( default_pipeline );
    environment = environment_lighting{ .lighting = { .environment = sky, .intensity = 2.0f } };
    render( *pipeline );
    CHECK( fake.last_constant_buffers.count( "ne.environment_background.cs" ) == 0 );   // 置いていなければ背景は描かない

    REQUIRE( pipeline->add( render_phase::after_lighting, "background", "ne.environment_background" ) );
    render( *pipeline );
    CHECK( last_frame<shader::environment_background_frame>( fake, "ne.environment_background.cs" ).cube == sky.get()->cube_bindless );
    CHECK( last_frame<shader::lighting_frame>( fake, "ne.lighting.cs" ).environment.intensity == doctest::Approx( 2.0f ) );
    CHECK( fake.errors.empty() );
    environment.reset();
}

TEST_CASE( "render::background_of: 背景は background、無ければ lighting。読み終わっていなければ値なし" )
{
    const environment_lighting none;
    CHECK_FALSE( background_of( none ) );
}

TEST_CASE( "shader::forward_frame / lighting_frame / environment_background_frame: 並び" )
{
    CHECK( offsetof( shader::forward_frame, light_illuminance ) == 16 );
    CHECK( offsetof( shader::forward_frame, environment ) == 32 );   // 環境光は 16 バイトの境界から(HLSL の構造体の並び)
    CHECK( offsetof( shader::lighting_frame, environment ) == 32 );
    CHECK( offsetof( shader::environment_light, rotation ) == 32 );
    CHECK( offsetof( shader::environment_light, sh ) == 48 );
    CHECK( offsetof( shader::environment_background_frame, intensity ) == 8 );
    CHECK( offsetof( shader::environment_background_frame, cube ) == 12 );
}

// --- 置けるフェーズ ---

TEST_CASE( "feature_type::phases: 組み込みの機能は置けるフェーズを持ち、名前だけで足した種類はどのフェーズでも" )
{
    feature_registry registry;
    register_builtin_features( registry );
    registry.add( ui::feature );
    CHECK( registry.phases( "ne.forward" ) == render_phase_set{ render_phase::lighting } );
    CHECK( registry.phases( "ne.gbuffer" ) == render_phase_set{ render_phase::opaque } );
    CHECK( registry.phases( "ne.taa" ) == render_phase_set{ render_phase::after_lighting } );
    CHECK( registry.phases( "ne.ui" ) == render_phase_set{ render_phase::after_output } );
    CHECK( registry.phases( "ne.debug.motion_vectors" ).contains( render_phase::post_process ) );
    CHECK_FALSE( registry.phases( "ne.debug.motion_vectors" ).contains( render_phase::opaque ) );
    CHECK( registry.phases( "ne.pick" ) == render_phase_set::all() );
    // どの組み込みの種類も、どこかのフェーズに置ける
    for( const feature_type_info& t : registry.type_infos() )
    {
        CAPTURE( t.name );
        CHECK_FALSE( t.phases.empty() );
        CHECK( t.phases == registry.phases( t.name ) );
    }

    registry.add( "test.anywhere", []( const feature_context& ) -> result<std::unique_ptr<render_feature>> { return make_error( "使わない" ); } );
    CHECK( registry.phases( "test.anywhere" ) == render_phase_set::all() );
    CHECK( registry.phases( "test.unknown" ) == render_phase_set::all() );
}

TEST_CASE_FIXTURE( renderer_fixture, "render_pipeline: 置けないフェーズにある機能は警告して、そのまま作る" )
{
    std::vector<std::string> warnings;
    std::mutex mutex;
    const log_subscription subscription( [ & ]( log_level level, std::string_view message ) {
        if( level == log_level::warning && message.find( "レンダーパイプライン" ) != std::string_view::npos )
        {
            std::scoped_lock lock( mutex );
            warnings.emplace_back( message );
        }
    } );
    const auto right = create_pipeline( forward_without_shadows );
    {
        std::scoped_lock lock( mutex );
        CHECK( warnings.empty() );
    }
    const auto wrong = create_pipeline( "prepare scene_upload ne.scene_upload\npost_process forward ne.forward\noutput output ne.output\n" );
    std::scoped_lock lock( mutex );
    REQUIRE( warnings.size() == 1 );
    CHECK( warnings[ 0 ].find( "forward" ) != std::string::npos );
    CHECK( warnings[ 0 ].find( "post_process" ) != std::string::npos );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.forward: msaa を付けると見本ごとに描いて forward.resolve で見本の数 1 にする。使えない数は少ない数に落とす" )
{
    const auto pipeline = create_pipeline( forward_without_shadows );
    render( *pipeline );
    CHECK( fake.last_constants.count( "ne.forward_resolve" ) == 0 );   // 既定は off

    REQUIRE( pipeline->set_parameter( "forward", "msaa", "4x" ) );
    render( *pipeline );
    INFO( fake.dump() );
    CHECK( fake.errors.empty() );   // パイプラインの見本の数が描く先と合っている
    REQUIRE( fake.last_constants.count( "ne.forward_resolve" ) == 1 );
    const std::vector<u32>& resolve = fake.last_constants.at( "ne.forward_resolve" );
    REQUIRE( resolve.size() == 4 );
    CHECK( resolve[ 3 ] == 4 );   // 見本の数
    for( u32 i = 0; i < 3; ++i )
    {
        CHECK( resolve[ i ] != shader::invalid_index );
    }
    bool color_ms = false;
    bool scene_color = false;
    for( const auto& [ handle, texture ] : fake.textures )
    {
        if( texture.name == "rg.forward.color_ms" || texture.name == "rg.forward.depth_ms" )
        {
            color_ms = color_ms || texture.name == "rg.forward.color_ms";
            CHECK( texture.desc.sample_count == 4 );
            CHECK( rhi::has_flag( texture.desc.usage, rhi::texture_usage::shader_resource ) );   // Texture2DMS で読む
        }
        if( texture.name == "rg.scene_color" )
        {
            scene_color = true;
            CHECK( texture.desc.sample_count == 1 );   // 後の機能はそのまま読む
        }
    }
    CHECK( color_ms );
    CHECK( scene_color );

    // 使えない数は、使える一番近い少ない数(警告)
    fake.max_sample_count = 2;
    REQUIRE( pipeline->set_parameter( "forward", "msaa", "8x" ) );
    render( *pipeline );
    CHECK( fake.errors.empty() );
    CHECK( fake.last_constants.at( "ne.forward_resolve" )[ 3 ] == 2 );

    // off に戻すと resolve しない
    REQUIRE( pipeline->set_parameter( "forward", "msaa", "off" ) );
    fake.last_constants.clear();
    render( *pipeline );
    CHECK( fake.errors.empty() );
    CHECK( fake.last_constants.count( "ne.forward_resolve" ) == 0 );
}
