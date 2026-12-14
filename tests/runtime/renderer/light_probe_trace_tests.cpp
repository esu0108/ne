// ne.light_probes のレイのベイク(DXR 1.1): scene_tlas_complete があればレイ(light_probes.trace → 区画を読む射影)、無いか ray.mode = off なら
// ラスター(6 面を描く)。レイのときは影のマップを描かず、1 フレームの数は ray.max_updates

#include "light_probe_support.h"
#include "support/wait.h"

#include "interop/light_probes.h"

#include <cstring>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

namespace
{
    constexpr std::string_view trace_pipeline = R"(
prepare      scene_upload ne.scene_upload
prepare      raytracing   ne.scene_raytracing
opaque       opaque       ne.gbuffer
after_opaque light_probes ne.light_probes
lighting     lighting     ne.lighting
output       output       ne.output
)";

    struct trace_fixture : renderer_fixture
    {
        void enable_raytracing()
        {
            fake.caps.raytracing_tier = 0x11;
            fake.caps.shader_model = 0x65;
        }

        // 静的な壁と、size のボリューム(1 m 間隔)
        void place( glm::vec3 size )
        {
            const entt::entity wall = scene.registry().create();
            scene.registry().emplace<scene::transform>( wall, scene::transform{ .position = glm::vec3( 0.0f, 0.0f, -3.0f ) } );
            scene.registry().emplace<scene::mesh_renderer>( wall, scene::mesh_renderer{ .mesh = meshes.load( guid{ 0, 1 } ), .static_object = true } );
            probe_volumes = light_probe_volumes{ .volumes = { { .key = 11, .world = glm::mat4( 1.0f ), .size = size } } };
        }

        std::unique_ptr<render_pipeline> pipeline()
        {
            auto created = create_pipeline( trace_pipeline );
            REQUIRE( created->set_parameter( "light_probes", "min_spacing", "1" ) );
            return created;
        }

        bool traced() const { return fake.last_constants.contains( "ne.light_probe_trace.cs" ); }
        bool rasterized() const { return fake.last_constants.contains( "ne.light_probe_project.cs" ); }
        bool shadow_drawn() const { return fake.last_constant_buffers.contains( "ne.light_probes.shadow" ); }
    };
}

TEST_CASE_FIXTURE( trace_fixture, "ne.light_probes: scene_tlas_complete があればレイでベイクし、影のマップもキャプチャも描かない" )
{
    enable_raytracing();
    place( glm::vec3( 2.0f, 1.0f, 1.0f ) );   // 2 個
    const auto p = pipeline();
    render( *p );
    INFO( fake.dump() );
    REQUIRE( traced() );
    CHECK( fake.last_constants.contains( "ne.light_probe_project_rays.cs" ) );
    CHECK_FALSE( rasterized() );
    CHECK_FALSE( shadow_drawn() );
    CHECK( fake.count( "viewport " ) == 0 );
    CHECK( fake.count( "dispatch 2 1 1" ) == 2 );   // trace と射影(プローブごとに 1 グループ)

    const std::vector<u32>& constants = fake.last_constants.at( "ne.light_probe_trace.cs" );   // shader::light_probe_trace_constants
    REQUIRE( constants.size() == 8 );
    CHECK( constants[ 0 ] >= 2000 );   // 偽の rhi の TLAS の番号
    CHECK( constants[ 6 ] == 1 );      // rays_per_block
    const u32 first_frame = constants[ 7 ];

    const std::vector<std::byte>& frame = fake.last_constant_buffers.at( "ne.light_probe_trace.cs" );   // shader::light_probe_trace_frame
    REQUIRE( frame.size() == sizeof( shader::light_probe_trace_frame ) );
    shader::light_probe_trace_frame trace{};
    std::memcpy( &trace, frame.data(), sizeof( trace ) );
    CHECK( trace.lighting.light_probes != shader::invalid_index );
    CHECK( trace.lighting.light_probe_index != shader::invalid_index );
    CHECK( trace.positions[ 0 ].w > 0.0f );   // 距離の上限
    CHECK( trace.positions[ 0 ].x != doctest::Approx( trace.positions[ 1 ].x ) );

    const std::vector<u32>& projected = fake.last_constants.at( "ne.light_probe_project_rays.cs" );   // shader::light_probe_project_constants
    REQUIRE( projected.size() == 4 );
    CHECK( projected[ 0 ] == shader::invalid_index );   // アトラスは無い
    CHECK( projected[ 3 ] != shader::invalid_index );   // レイのベイクがまとめた区画

    render( *p );
    REQUIRE( traced() );
    CHECK( fake.last_constants.at( "ne.light_probe_trace.cs" )[ 7 ] == first_frame + 1 );   // 区画の中の向きを変える
}

TEST_CASE_FIXTURE( trace_fixture, "ne.light_probes: ray.mode = off か DXR に対応していなければラスター" )
{
    SUBCASE( "off" )
    {
        enable_raytracing();
        place( glm::vec3( 2.0f, 1.0f, 1.0f ) );
        const auto p = pipeline();
        REQUIRE( p->set_parameter( "light_probes", "ray.mode", "off" ) );
        render( *p );
        CHECK( rasterized() );
        CHECK_FALSE( traced() );
        CHECK( shadow_drawn() );
    }
    SUBCASE( "静的な物の BLAS がそろうまで(scene_tlas だけで scene_tlas_complete が無い)" )
    {
        enable_raytracing();
        place( glm::vec3( 2.0f, 1.0f, 1.0f ) );
        const mesh_asset lods = meshes.load( guid{ 0, 4 } );   // 壁と違うメッシュの静的な物
        test::pump_until( [ & ] { return lods.ready(); }, [ & ] { meshes.update(); } );
        const entt::entity other = scene.registry().create();
        scene.registry().emplace<scene::transform>( other );
        scene.registry().emplace<scene::mesh_renderer>( other, scene::mesh_renderer{ .mesh = lods, .static_object = true } );
        const auto p = pipeline();
        REQUIRE( p->set_parameter( "raytracing", "max_blas_builds", "1" ) );
        render( *p );
        CHECK( rasterized() );
        CHECK_FALSE( traced() );
        render( *p );   // そろった
        CHECK( traced() );
    }
    SUBCASE( "DXR に対応していない(レイのシェーダーも作らない)" )
    {
        place( glm::vec3( 2.0f, 1.0f, 1.0f ) );
        const auto p = pipeline();
        render( *p );
        CHECK( rasterized() );
        CHECK_FALSE( traced() );
    }
}

TEST_CASE_FIXTURE( trace_fixture, "ne.light_probes: 1 フレームにベイクする数は、レイなら ray.max_updates、ラスターなら raster.max_updates" )
{
    place( glm::vec3( 6.0f, 2.0f, 2.0f ) );   // 24 個
    SUBCASE( "レイ" )
    {
        enable_raytracing();
        const auto p = pipeline();
        render( *p );
        CHECK( traced() );
        CHECK( fake.count( "dispatch 24 1 1" ) == 2 );   // ray.max_updates 32 まで
        REQUIRE( p->set_parameter( "light_probes", "ray.max_updates", "16" ) );
        render( *p );
        CHECK( fake.count( "dispatch 16 1 1" ) == 2 );
    }
    SUBCASE( "ラスター" )
    {
        const auto p = pipeline();
        render( *p );
        CHECK( rasterized() );
        CHECK( fake.has( "dispatch 8 1 1" ) );
    }
}
