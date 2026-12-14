// ne.material_preview(エディタのマテリアルのタブの確認の球)

#include "renderer_fixture.h"
#include "support/wait.h"

#include "ne/app/standard_pipeline.h"

#include "interop/environment_background.h"
#include "interop/material_preview.h"

#include <cstring>
#include <format>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

namespace
{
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

    const std::string sphere_draw =
        std::format( "draw {}", shader::material_preview_rings * shader::material_preview_segments * 6 );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.material_preview: 入力のマテリアルと光で球を描く。入力が無ければ背景だけ。常駐描画シーンは描かない" )
{
    const auto pipeline = create_pipeline( app::material_preview_pipeline );
    render( *pipeline );
    CHECK( fake.errors.empty() );
    CHECK_FALSE( fake.has( sphere_draw ) );
    CHECK( fake.last_constant_buffers.count( "ne.material_preview" ) == 0 );

    material_preview p;
    p.material.base_color = { 0.5f, 0.25f, 1.0f, 1.0f };
    p.material.roughness = 0.3f;
    p.material.base_color_texture = 7;
    p.group_flags = shader::draw_group_flag_double_sided | shader::draw_group_flag_alpha_mask;
    p.light_direction = glm::vec3( 0.0f, -2.0f, 0.0f );
    p.light_illuminance = glm::vec3( 3.0f );
    preview = p;
    render( *pipeline );
    CHECK( fake.errors.empty() );
    CHECK( fake.count( sphere_draw ) == 1 );
    CHECK( fake.last_constant_buffers.count( "ne.gbuffer" ) == 0 );
    CHECK( fake.last_constant_buffers.count( "ne.forward" ) == 0 );
    const shader::material_preview_frame frame = last_frame<shader::material_preview_frame>( fake, "ne.material_preview" );
    CHECK( frame.surface.base_color.y == doctest::Approx( 0.25f ) );
    CHECK( frame.surface.roughness == doctest::Approx( 0.3f ) );
    CHECK( frame.surface.base_color_texture == 7u );
    CHECK( frame.flags == p.group_flags );
    CHECK( frame.light_direction.y == doctest::Approx( -1.0f ) );   // 正規化する
    CHECK( frame.light_illuminance.x == doctest::Approx( 3.0f ) );
    CHECK( frame.environment.cube == shader::invalid_index );        // 環境が無い: 半球の色
    CHECK( frame.environment.sky_ambient.z == doctest::Approx( directional_light{}.sky_ambient.z ) );
    CHECK( frame.environment.brdf_lut != shader::invalid_index );
    preview.reset();
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.material_preview: 環境があれば環境光と背景に使う" )
{
    environment_assets environments{ *device, database, *jobs };
    environment_asset sky = environments.load( guid{ 0, 7 } );
    test::pump_until( [ & ] { return sky.ready(); }, [ & ] { environments.update(); } );
    const auto pipeline = create_pipeline( app::material_preview_pipeline );
    environment = environment_lighting{ .lighting = { .environment = sky, .intensity = 2.0f } };
    preview = material_preview{};
    render( *pipeline );
    CHECK( fake.errors.empty() );
    const shader::material_preview_frame frame = last_frame<shader::material_preview_frame>( fake, "ne.material_preview" );
    CHECK( frame.environment.cube == sky.get()->cube_bindless );
    CHECK( frame.environment.intensity == doctest::Approx( 2.0f ) );
    CHECK( last_frame<shader::environment_background_frame>( fake, "ne.environment_background.cs" ).cube == sky.get()->cube_bindless );
    environment.reset();
    preview.reset();
}
