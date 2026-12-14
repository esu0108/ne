// 環境光(IBL): render::environment_assets と、ne.lighting の環境の定数・共通の BRDF の表

#include "renderer_fixture.h"
#include "support/wait.h"

#include "ne/asset/brdf_lut_format.h"
#include "render/features/lighting_common.h"

#include "interop/lighting.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <string_view>
#include <vector>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

namespace
{
    constexpr std::string_view lighting_shader = "ne.lighting.cs";
    constexpr u32 gbuffer_d_index = offsetof( shader::lighting_constants, gbuffer_d ) / sizeof( u32 );

    const std::vector<u32>& lighting_constants( const test::fake_device& fake )
    {
        const auto found = fake.last_constants.find( lighting_shader );
        REQUIRE( found != fake.last_constants.end() );
        return found->second;
    }

    // ne.lighting の環境光の定数(shader::lighting_frame::environment)
    shader::environment_light lighting_environment( const test::fake_device& fake )
    {
        const auto found = fake.last_constant_buffers.find( lighting_shader );
        REQUIRE( found != fake.last_constant_buffers.end() );
        REQUIRE( found->second.size() == sizeof( shader::lighting_frame ) );
        shader::lighting_frame frame;
        std::memcpy( &frame, found->second.data(), sizeof( frame ) );
        return frame.environment;
    }
}

TEST_CASE_FIXTURE( renderer_fixture, "環境: キューブマップ(面 × mip)を作り、ne.lighting が SH・回転・強さとバインドレスの番号で使う。BRDF の表は共通" )
{
    environment_assets environments{ *device, database, *jobs };
    environment_asset sky = environments.load( guid{ 0, 7 } );
    const auto pipeline = create_pipeline( default_pipeline );

    // 読み込み中は使わない(半球の環境光)
    environment = environment_lighting{ .lighting = { .environment = sky, .intensity = 2.0f, .rotation = std::numbers::pi_v<float> / 2.0f } };
    render( *pipeline );
    CHECK( lighting_environment( fake ).cube == rhi::invalid_bindless_index );
    const u32 brdf_lut = lighting_environment( fake ).brdf_lut;   // 環境が無くても使う(半球の環境光のスペキュラ)
    CHECK( brdf_lut != rhi::invalid_bindless_index );
    CHECK( lighting_constants( fake )[ gbuffer_d_index ] != rhi::invalid_bindless_index );   // シェーディングモデルごとの値

    test::pump_until( [ & ] { return sky.ready(); }, [ & ] { environments.update(); } );
    const gpu_environment& loaded = *sky.get();
    CHECK( loaded.face_size == 8 );
    CHECK( loaded.mip_count == 4 );
    CHECK( loaded.irradiance_sh[ 8 ].z == doctest::Approx( 2.7f ) );
    const rhi::texture_desc cube = device->texture_description( loaded.cube );
    CHECK( cube.dimension == rhi::texture_dimension::cube );
    CHECK( cube.array_size == 6 );
    CHECK( cube.mip_levels == 4 );
    CHECK( cube.texture_format == rhi::format::bc6h_ufloat );
    CHECK( fake.textures.at( loaded.cube.value() ).initial_data_count == 24 );

    render( *pipeline );
    const shader::environment_light e = lighting_environment( fake );
    CHECK( e.cube == loaded.cube_bindless );
    CHECK( e.brdf_lut == brdf_lut );
    // SH はそのまま送り、強さはシェーダーがディフューズ・スペキュラ・背景にまとめて掛ける
    CHECK( e.sh[ 0 ].x == doctest::Approx( 0.1f ) );
    CHECK( e.sh[ 8 ].z == doctest::Approx( 2.7f ) );                          // 係数 8 の b
    CHECK( e.rotation.x == doctest::Approx( 0.0f ).epsilon( 1e-6 ) );         // cos 90°
    CHECK( e.rotation.y == doctest::Approx( 1.0f ) );                         // sin 90°
    CHECK( e.intensity == doctest::Approx( 2.0f ) );                          // 強さ
    CHECK( e.max_mip == doctest::Approx( 3.0f ) );                            // mip の数 − 1

    // 外すと半球の環境光に戻る。参照が無くなれば次の update() で解放する
    environment.reset();
    render( *pipeline );
    CHECK( lighting_environment( fake ).cube == rhi::invalid_bindless_index );
    const u32 cube_handle = loaded.cube.value();
    sky = {};
    environments.update();
    CHECK( fake.textures.count( cube_handle ) == 0 );
}

TEST_CASE_FIXTURE( renderer_fixture, "features::make_environment_light: 読み終わった環境があれば IBL の値、無ければ半球の色だけ(光を求める機能とベイクが共有)" )
{
    environment_assets environments{ *device, database, *jobs };
    environment_asset sky = environments.load( guid{ 0, 7 } );
    render_view view;
    view.light.sky_ambient = glm::vec3( 1.0f, 2.0f, 3.0f );
    view.light.ground_ambient = glm::vec3( 0.5f, 0.25f, 0.125f );

    // 環境が無い: 半球の色。回転なし、強さ 1、SH は 0
    shader::environment_light e = features::make_environment_light( view, 42 );
    CHECK( e.cube == shader::invalid_index );
    CHECK( e.brdf_lut == 42u );
    CHECK( e.sky_ambient.y == doctest::Approx( 2.0f ) );
    CHECK( e.ground_ambient.z == doctest::Approx( 0.125f ) );
    CHECK( e.rotation.x == doctest::Approx( 1.0f ) );
    CHECK( e.rotation.y == doctest::Approx( 0.0f ) );
    CHECK( e.intensity == doctest::Approx( 1.0f ) );
    CHECK( e.max_mip == doctest::Approx( 0.0f ) );
    CHECK( e.sh[ 0 ].x == doctest::Approx( 0.0f ) );
    CHECK( features::make_environment_light( view ).brdf_lut == shader::invalid_index );   // ベイクはスペキュラを求めない

    // 読み込み中は使わない
    view.parameters.set( environment_lighting{ .lighting = { .environment = sky, .intensity = 2.0f, .rotation = std::numbers::pi_v<float> } } );
    CHECK( features::make_environment_light( view ).cube == shader::invalid_index );

    // 読み終わった: キューブ・SH・回転・強さ・mip。半球の色はそのまま入れる
    test::pump_until( [ & ] { return sky.ready(); }, [ & ] { environments.update(); } );
    e = features::make_environment_light( view, 42 );
    CHECK( e.cube == sky.get()->cube_bindless );
    CHECK( e.brdf_lut == 42u );
    CHECK( e.sh[ 8 ].z == doctest::Approx( 2.7f ) );
    CHECK( e.rotation.x == doctest::Approx( -1.0f ) );   // cos 180°
    CHECK( e.rotation.y == doctest::Approx( 0.0f ).epsilon( 1e-6 ) );
    CHECK( e.intensity == doctest::Approx( 2.0f ) );
    CHECK( e.max_mip == doctest::Approx( 3.0f ) );
    CHECK( e.sky_ambient.x == doctest::Approx( 1.0f ) );
    view.parameters = {};   // 環境の置き場より先に参照を外す
}

TEST_CASE( "ne.lighting: 共通の BRDF の表(shaders/ne.brdf_lut.bin)が無いか大きさが違えば作れない" )
{
    std::unique_ptr<rhi::device> device = test::create_fake_device();
    const test::shader_folder shaders{ "ne.lighting.cs" };
    feature_registry registry;
    register_builtin_features( registry );
    const feature_context context{ *device, shaders.path() };
    const std::filesystem::path lut = shaders.path() / asset::brdf_lut_format::file_name;
    {
        auto lighting = registry.create( "ne.lighting", context );
        REQUIRE( lighting.has_value() );
        // 128² の R16G16_FLOAT
        const auto& textures = test::fake( *device ).textures;
        const auto table = std::find_if( textures.begin(), textures.end(), []( const auto& t ) { return t.second.name == "ne.brdf_lut"; } );
        REQUIRE( table != textures.end() );
        CHECK( table->second.desc.width == asset::brdf_lut_format::size );
        CHECK( table->second.desc.texture_format == rhi::format::r16g16_float );
        CHECK( table->second.initial_data_count == 1 );
    }
    // 読んだ表は context の置き場に残るので、読み直しを確認するには新しい置き場で作る
    std::ofstream( lut, std::ios::binary | std::ios::trunc ) << "short";
    CHECK( !registry.create( "ne.lighting", feature_context{ *device, shaders.path() } ) );
    std::filesystem::remove( lut );
    CHECK( !registry.create( "ne.lighting", feature_context{ *device, shaders.path() } ) );
}

TEST_CASE( "BRDF の表は共有のリソース: 光を求める 4 つの機能を同じ置き場で作ると、表は 1 回だけ読み、同じテクスチャを使う" )
{
    std::unique_ptr<rhi::device> device = test::create_fake_device();
    const test::shader_folder shaders{ "ne.lighting.cs", "ne.forward.vs", "ne.forward.ps", "ne.forward_clip.ps", "ne.forward_resolve.vs",
                                       "ne.forward_resolve.ps", "ne.material_preview.vs", "ne.material_preview.ps", "ne.mesh_preview.vs",
                                       "ne.mesh_preview.ps" };
    feature_registry registry;
    register_builtin_features( registry );
    const auto& textures = test::fake( *device ).textures;
    const auto tables = [ & ] {
        return std::count_if( textures.begin(), textures.end(), []( const auto& t ) { return t.second.name == "ne.brdf_lut"; } );
    };
    std::vector<std::unique_ptr<render_feature>> created;
    {
        const feature_context context{ *device, shaders.path() };
        created.push_back( registry.create( "ne.lighting", context ).value() );
        // 1 つ目で読んだ後はファイルが無くても作れる(読み直さない)
        std::filesystem::remove( shaders.path() / asset::brdf_lut_format::file_name );
        for( const std::string_view type : { "ne.forward", "ne.material_preview", "ne.mesh_preview" } )
        {
            auto feature = registry.create( type, context );
            REQUIRE_MESSAGE( feature, type );
            created.push_back( std::move( feature ).value() );
        }
        CHECK( tables() == 1 );
        const shared_texture first = context.brdf_lut().value();
        const shared_texture again = context.brdf_lut().value();
        CHECK( first.texture == again.texture );
        CHECK( first.bindless == again.bindless );
        CHECK( first.bindless == device->bindless_index( first.texture->get() ) );
    }
    // 置き場(context)が先に消えても、使う機能がある間は残り、最後の機能と一緒に消える
    CHECK( tables() == 1 );
    created.pop_back();
    CHECK( tables() == 1 );
    created.clear();
    CHECK( tables() == 0 );
}
