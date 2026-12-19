// ne.mesh_preview(エディタのメッシュのタブの 3D)

#include "renderer_fixture.h"

#include "ne/app/standard_pipeline.h"

#include "interop/mesh_preview.h"
#include "ne/interop/gpu_scene.h"
#include "support/wait.h"

#include <cstring>
#include <thread>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

namespace
{
    template <class T>
    T last_value( const std::map<std::string, std::vector<std::byte>, std::less<>>& recorded, std::string_view pipeline )
    {
        const auto found = recorded.find( pipeline );
        REQUIRE_MESSAGE( found != recorded.end(), pipeline );
        REQUIRE( found->second.size() == sizeof( T ) );
        T value;
        std::memcpy( &value, found->second.data(), sizeof( T ) );
        return value;
    }

    shader::mesh_preview_draw last_draw( const test::fake_device& fake, std::string_view pipeline )
    {
        const auto found = fake.last_constants.find( pipeline );
        REQUIRE_MESSAGE( found != fake.last_constants.end(), pipeline );
        REQUIRE( found->second.size() == sizeof( shader::mesh_preview_draw ) / 4 );
        shader::mesh_preview_draw value;
        std::memcpy( &value, found->second.data(), sizeof( value ) );
        return value;
    }

    mesh_asset loaded( mesh_assets& meshes, const guid& id )
    {
        mesh_asset mesh = meshes.load( id );
        test::pump_until( [ & ] { return mesh.ready() || mesh.failed(); }, [ & ] {
            meshes.update();
            std::this_thread::yield();
        } );
        REQUIRE( mesh.ready() );
        return mesh;
    }
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.mesh_preview: サブメッシュごとに、片面・両面のパイプラインでインデックスを付けて描く。入力が無ければ背景だけ" )
{
    const auto pipeline = create_pipeline( app::mesh_preview_pipeline );
    render( *pipeline );
    CHECK( fake.errors.empty() );
    CHECK_FALSE( fake.has( "draw_indexed 3" ) );
    CHECK( fake.last_constant_buffers.count( "ne.mesh_preview" ) == 0 );

    mesh_view = mesh_preview{ .mesh = loaded( meshes, guid{ 0, 8 } ), .materials = slot_materials(), .mode = mesh_preview_mode::submeshes };
    render( *pipeline );
    CHECK( fake.errors.empty() );
    CHECK( fake.count( "draw_indexed 3" ) == 3 );   // 三角形 1 つのサブメッシュ 3 つ
    CHECK( fake.last_constant_buffers.count( "ne.gbuffer" ) == 0 );
    const auto frame = last_value<shader::mesh_preview_frame>( fake.last_constant_buffers, "ne.mesh_preview" );
    CHECK( frame.mode == shader::mesh_preview_mode_submeshes );
    CHECK( frame.positions != shader::invalid_index );
    CHECK( frame.material_count == 3 );   // スロット 3 つ(1 つ目は空 = 既定)
    CHECK( frame.skin == shader::invalid_index );
    CHECK( frame.morph_count == 0 );
    CHECK( frame.selected_joint == shader::invalid_index );
    CHECK( frame.environment.brdf_lut != shader::invalid_index );
    // 1 つ目は空のスロット(既定のマテリアル・片面)、2・3 つ目は両面(最後のものを見る)
    const shader::mesh_preview_draw single = last_draw( fake, "ne.mesh_preview" );
    CHECK( single.submesh == 0 );
    CHECK( single.material == shader::invalid_index );
    const shader::mesh_preview_draw both = last_draw( fake, "ne.mesh_preview_double_sided" );
    CHECK( both.submesh == 2 );
    CHECK( both.material == 2 );
    CHECK( ( both.flags & shader::draw_group_flag_double_sided ) != 0 );
    mesh_view.reset();
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.mesh_preview: ブレンドシェイプの重みは既定との差で渡し、ボーンの重みはスキンのジョイントを選ぶ。LOD は LOD の数に収める" )
{
    const auto pipeline = create_pipeline( app::mesh_preview_pipeline );
    const float weights[] = { 1.0f };   // open だけ(wide は既定のまま)
    mesh_view = mesh_preview{ .mesh = loaded( meshes, guid{ 0, 6 } ),
                              .mode = mesh_preview_mode::bone_weights,
                              .selected_joint = 1,
                              .morph_weights = { std::begin( weights ), std::end( weights ) } };
    render( *pipeline );
    CHECK( fake.errors.empty() );
    auto frame = last_value<shader::mesh_preview_frame>( fake.last_constant_buffers, "ne.mesh_preview" );
    CHECK( frame.skin != shader::invalid_index );
    CHECK( frame.morph_ranges != shader::invalid_index );
    CHECK( frame.morph_count == 2 );
    CHECK( frame.morph_weights[ 0 ].x == doctest::Approx( 1.0f ) );   // open: 1 − 0
    CHECK( frame.morph_weights[ 0 ].y == doctest::Approx( 0.0f ) );   // wide: 既定 0.5 のまま
    CHECK( frame.selected_joint == 1u );

    mesh_view->selected_joint = 7;   // ジョイントは 3 つ
    render( *pipeline );
    frame = last_value<shader::mesh_preview_frame>( fake.last_constant_buffers, "ne.mesh_preview" );
    CHECK( frame.selected_joint == shader::invalid_index );

    mesh_view = mesh_preview{ .mesh = loaded( meshes, guid{ 0, 4 } ), .lod = 9 };   // LOD 3 つ
    render( *pipeline );
    frame = last_value<shader::mesh_preview_frame>( fake.last_constant_buffers, "ne.mesh_preview" );
    CHECK( frame.lod == 2u );
    CHECK( frame.morph_count == 0 );
    mesh_view.reset();
}
