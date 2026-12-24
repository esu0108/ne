#pragma once

// 描画の機能のテストが使うツール: 偽の rhi の上の renderer と常駐描画シーン(renderer_fixture)、既定のパイプライン、
// build() に渡されたビューを覚える機能(view_recorder)。
// テストは機能ごとのファイルに分ける(tests/runtime/renderer/*_tests.cpp)。

#include "support/fake_rhi.h"
#include "support/wait.h"
#include "support/test_assets.h"

#include "ne/asset/asset_database.h"
#include "ne/render/atmosphere.h"
#include "ne/job/job.h"
#include "ne/render/builtin_features.h"
#include "ne/render/depth_of_field.h"
#include "ne/render/environment.h"
#include "ne/render/environment_capture.h"
#include "ne/render/gpu_scene.h"
#include "ne/render/indirect_renderer.h"
#include "ne/render/ddgi.h"
#include "ne/render/irradiance_volume.h"
#include "ne/render/lightmaps.h"
#include "ne/render/local_lights.h"
#include "ne/render/material_assets.h"
#include "ne/render/material_preview.h"
#include "ne/render/mesh_assets.h"
#include "ne/render/mesh_preview.h"
#include "ne/render/particles.h"
#include "ne/render/outline.h"
#include "ne/render/picking.h"
#include "ne/render/render_pipeline.h"
#include "ne/render/renderer.h"
#include "ne/render/slots.h"
#include "ne/scene/debug_draw.h"
#include "ne/scene/scene.h"
#include "ne/ui/render_feature.h"

#include <doctest/doctest.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::render::testing
{
    inline constexpr std::string_view default_pipeline = R"(
prepare      scene_upload ne.scene_upload
opaque       opaque       ne.gbuffer
after_opaque gtao         ne.gtao
after_opaque shadows      ne.directional_shadows
lighting     lighting     ne.lighting
after_lighting taa        ne.taa
post_process bloom        ne.bloom
post_process exposure     ne.exposure
output       tonemap      ne.tonemap
output       output       ne.output
)";

    inline asset::asset_database create_test_assets( test::asset_folder& folder )
    {
        folder.add_mesh( guid{ 0, 1 }, 2 );
        folder.add_skinned_mesh( guid{ 0, 2 }, guid{ 0, 3 }, 3 );   // ジョイント 3 つ(スケルトンのファイルは要らない)
        folder.add_mesh( guid{ 0, 4 }, 2, 3 );       // LOD 3 つ(誤差 0、0.1、0.2)
        folder.add_morph_mesh( guid{ 0, 5 } );                     // ブレンドシェイプ 2 つ
        folder.add_morph_mesh( guid{ 0, 6 }, guid{ 0, 3 }, 3 );    // ブレンドシェイプとスキン
        folder.add_environment( guid{ 0, 7 } );
        folder.add_environment( guid{ 0, 9 } );                    // 背景用の別の環境
        folder.add_material_mesh( guid{ 0, 8 } );                  // スロット opaque・masked・double_sided
        folder.add_material( guid{ 0, 12 }, test::masked_material );         // 両面でアルファで抜く
        folder.add_material( guid{ 0, 13 }, test::double_sided_material );   // 両面だけ
        folder.add_floor_mesh( guid{ 0, 10 }, 1.0f, 0.0f, true );   // ライトマップの UV のある床(2 m × 2 m)
        folder.add_lightmap( guid{ 0, 11 } );                        // ライトマップ 2 ページ(8²)
        folder.finish();
        return asset::asset_database::load( folder.path() ).value();
    }

    struct renderer_fixture
    {
        std::unique_ptr<job::scheduler> jobs = job::scheduler::create( { .worker_threads = 2 } ).value();
        std::unique_ptr<rhi::device> device = test::create_fake_device();
        test::fake_device& fake = test::fake( *device );
        std::unique_ptr<rhi::swap_chain> swap_chain = device->create_swap_chain( { .width = 320, .height = 180 } ).value();
        test::shader_folder shaders{
            "ne.instance_reset.cs", "ne.instance_cull.cs", "ne.instance_compact.cs", "ne.output.vs", "ne.output.ps", "ne.gbuffer.vs", "ne.gbuffer.ps", "ne.gbuffer_depth.vs", "ne.gbuffer_depth_mask.ps", "ne.gbuffer_depth_fade.ps",
            "ne.lighting.cs", "ne.forward.vs", "ne.forward.ps", "ne.forward_clip.ps", "ne.forward_resolve.vs", "ne.forward_resolve.ps", "ne.material_preview.vs", "ne.material_preview.ps", "ne.mesh_preview.vs", "ne.mesh_preview.ps", "ne.shadow.vs", "ne.shadow_mask.vs", "ne.shadow_mask.ps", "ne.gtao_prefilter.cs", "ne.gtao_main.cs", "ne.gtao_denoise.cs",
            "ne.debug_ambient_occlusion.cs", "ne.exposure_clear.cs", "ne.exposure_histogram.cs", "ne.exposure_adapt.cs",
            "ne.bloom_downsample.cs", "ne.bloom_upsample.cs", "ne.tonemap.cs", "ne.taa.cs", "ne.motion_blur_tiles.cs", "ne.motion_blur_neighbors.cs", "ne.motion_blur_gather.cs", "ne.dof_setup.cs", "ne.dof_neighbors.cs", "ne.dof_gather.cs", "ne.dof_postfilter.cs", "ne.dof_composite.cs", "ne.debug_circle_of_confusion.cs", "ne.outline_mask.vs", "ne.outline_mask.ps", "ne.outline_seed.cs", "ne.outline_flood.cs", "ne.outline_composite.vs", "ne.outline_composite.ps", "ne.debug_motion_vectors.cs", "ne.deform.cs",
            "ne.ui.vs", "ne.ui.ps", "ne.ui_backdrop_down.cs", "ne.ui_backdrop_blur.cs", "ne.compose.ps", "ne.light_cull.cs", "ne.debug_light_clusters.cs", "ne.debug_draw.vs", "ne.debug_draw.ps", "ne.terrain_gbuffer.vs", "ne.terrain_gbuffer.ps", "ne.terrain_depth.ps", "ne.terrain_gbuffer_vt.ps", "ne.terrain_vt_bake.cs", "ne.terrain_vt_clear.cs", "ne.terrain_vt_begin.cs", "ne.terrain_vt_parents.cs", "ne.terrain_vt_mark.cs", "ne.terrain_vt_invalidate.cs", "ne.terrain_vt_victims.cs", "ne.terrain_vt_assign.cs", "ne.terrain_grass.vs", "ne.terrain_grass.ps", "ne.terrain_grass_cull.cs", "ne.terrain_shadow.vs", "ne.terrain_overlay.vs", "ne.terrain_overlay.ps", "ne.terrain_water.vs", "ne.terrain_water.ps", "ne.terrain_water_guide.ps", "ne.terrain_water_reflection_trace.cs", "ne.terrain_water_reflection_temporal.cs", "ne.terrain_water_copy.cs", "ne.terrain_caustics.vs", "ne.terrain_caustics.ps", "ne.terrain_caustics_use.cs", "ne.terrain_caustics_shifts.cs", "ne.terrain_caustics_mips.cs", "ne.terrain_canopy.cs", "ne.shallow_water_reset.cs", "ne.shallow_water_copy.cs", "ne.shallow_water_faces.cs", "ne.shallow_water_limit.cs", "ne.shallow_water_apply.cs", "ne.shallow_water_depth.cs", "ne.shallow_water_falls.cs", "ne.shallow_water_wet.cs", "ne.shallow_water_shore.cs", "ne.foliage_count.cs", "ne.foliage_prefix.cs", "ne.foliage_write.cs", "ne.foliage.vs", "ne.foliage.ps", "ne.foliage_mask.ps", "ne.foliage_depth.ps", "ne.foliage_depth_mask.ps", "ne.foliage_shadow.vs", "ne.foliage_shadow_mask.vs", "ne.foliage_shadow_mask.ps",
            "ne.pick.vs", "ne.pick.ps", "ne.pick_resolve.cs", "ne.local_shadow_fill.vs", "ne.local_shadow_copy.ps",
            "ne.ddgi_capture.vs", "ne.ddgi_capture.ps", "ne.ddgi_project.cs", "ne.ddgi_debug.vs", "ne.ddgi_debug.ps", "ne.debug_raytrace.cs", "ne.reflections_trace.cs", "ne.reflections_rays.cs", "ne.particles_begin.cs", "ne.particles_simulate.cs", "ne.particles_emit.cs", "ne.particles_args.cs", "ne.particles.vs", "ne.particles.ps", "ne.particles_compose.cs", "ne.particles_sort_init.cs", "ne.particles_sort_keys.cs", "ne.particles_sort_local.cs", "ne.particles_sort_merge.cs", "ne.particles_sort_local_merge.cs", "ne.reflections_screen.cs", "ne.depth_pyramid.cs", "ne.reflections_temporal.cs", "ne.reflections_spatial.cs", "ne.reflections_upsample.cs", "ne.debug_reflections.cs", "ne.ddgi_trace.cs", "ne.ddgi_project_rays.cs",
            "ne.environment_capture.cs", "ne.lightmap_clear.cs", "ne.lightmap_raster.cs", "ne.lightmap_relocate.cs", "ne.lightmap_trace.cs", "ne.lightmap_resolve.cs", "ne.lightmap_denoise.cs", "ne.lightmap_dilate.cs", "ne.lightmap_pack.cs", "ne.lightmap_encode.cs", "ne.irradiance_probe_clear.cs", "ne.irradiance_probe_trace.cs",
            "ne.environment_background.cs", "ne.atmosphere_transmittance.cs", "ne.atmosphere_multiple_scattering.cs", "ne.atmosphere_sky_view.cs", "ne.atmosphere_aerial.cs", "ne.atmosphere_apply.cs" };
        test::asset_folder folder;
        asset::asset_database database = create_test_assets( folder );
        texture_assets textures{ *device, database, *jobs };
        mesh_assets meshes{ *device, database, *jobs };
        material_assets materials{ database, *jobs, textures };
        std::unique_ptr<indirect_renderer> indirect = indirect_renderer::create( *device, shaders.path() ).value();
        gpu_scene gpu{ *device, [ this ]( const guid& id ) { return materials.load( id ); } };   // メッシュの既定のマテリアル(runtime と同じ)
        renderer frame_renderer{ *device };
        scene::scene scene;
        feature_registry registry;

        renderer_fixture()
        {
            register_builtin_features( registry );
            registry.add( ui::feature );
            mesh_asset mesh = meshes.load( guid{ 0, 1 } );
            test::pump_until( [ & ] { return mesh.ready(); }, [ & ] { meshes.update(); } );
            for( int i = 0; i < 10; ++i )
            {
                const entt::entity e = scene.registry().create();
                scene::transform t;
                t.position = glm::vec3( static_cast<float>( i ), 0.0f, -5.0f );
                scene.registry().emplace<scene::transform>( e, t );
                scene.registry().emplace<scene::mesh_renderer>( e, mesh );
            }
        }

        ~renderer_fixture()
        {
            scene.registry().clear();
            gpu.apply( scene.extract_changes() );
        }

        // マテリアルを読み終えるまで待つ
        material_asset load_material( const guid& id )
        {
            material_asset material = materials.load( id );
            for( int i = 0; i < 10000 && !material.ready() && !material.failed(); ++i )
            {
                materials.update();
                textures.update();
            }
            REQUIRE( material.ready() );
            return material;
        }

        // guid{ 0, 8 } のスロット(opaque・masked・double_sided)に割り当てるマテリアル(opaque は空 = 既定)
        std::vector<material_asset> slot_materials()
        {
            return { material_asset{}, load_material( guid{ 0, 12 } ), load_material( guid{ 0, 13 } ) };
        }

        std::unique_ptr<render_pipeline> create_pipeline( std::string_view text )
        {
            auto created = render_pipeline::create( render_pipeline_desc::parse( text ).value(), registry, { *device, shaders.path() } );
            REQUIRE_MESSAGE( created, ( created ? std::string() : created.error().message ) );
            return std::move( created ).value();
        }

        std::optional<lod_settings> lod;   // 無ければ既定(フェードあり)
        bool with_scene = true;            // false なら scene_source を入れない
        std::vector<local_light> lights;   // 空でなければ local_lights に入れる
        scene::debug_lines debug;          // 空でなければ入れる
        std::vector<pick_request> picks;   // 空でなければ picking に入れる
        std::optional<camera_lens> lens;   // あれば camera_lens に入れる
        std::optional<selection_outline> outline;   // あれば selection_outline に入れる
        std::optional<environment_lighting> environment;   // あれば environment_lighting に入れる
        directional_light sun;                             // ビューの平行光源
        std::optional<material_preview> preview;           // あれば material_preview に入れる
        std::optional<mesh_preview> mesh_view;             // あれば mesh_preview に入れる
        std::vector<pick_hit> pick_results;   // 描いたフレームの pick_hits を足していく
        std::optional<ddgi_volumes> probe_volumes;          // あれば ddgi_volumes に入れる
        u64 probe_readback = 0;                             // 0 でなければ ddgi_readback に入れる
        ddgi_bake probe_bake;                               // request が 0 でなければ入れる
        std::vector<ddgi_snapshot> probe_snapshots;         // 描いたフレームの ddgi_snapshots を足していく
        std::vector<ddgi_bake_result> probe_bakes;          // 描いたフレームの ddgi_bake_results を足していく
        std::optional<lightmap_bake> lightmap;              // あれば lightmap_bake に入れる
        std::optional<lightmap_view> lightmap_textures;     // あれば lightmap_view に入れる
        std::optional<irradiance_volumes> irradiance;       // あれば irradiance_volumes に入れる
        std::vector<lightmap_bake_result> lightmap_results; // 描いたフレームの lightmap_bake_results を足していく
        std::optional<environment_capture_request> capture;   // あれば入れる
        std::optional<particle_frame> particles;              // あれば入れる
        std::vector<environment_capture_face> captured;       // 描いたフレームの environment_capture_results を足していく

        void render( render_pipeline& pipeline, const glm::vec3& eye = glm::vec3( 0, 5, 10 ), const scene::scene_delta* extra = nullptr,
                     const ui::draw_list* draws = nullptr, std::span<const ui::world_ui_panel> world_ui = {} )
        {
            scene::scene_delta delta = scene.extract_changes();
            if( extra )
            {
                delta.skins = extra->skins;
                delta.skin_matrices = extra->skin_matrices;
                delta.morphs = extra->morphs;
                delta.morph_weights = extra->morph_weights;
            }
            gpu.apply( delta );
            render_view view;
            view.camera = render_camera::from( glm::lookAt( eye, glm::vec3( 0 ), glm::vec3( 0, 1, 0 ) ),
                                               math::perspective_reversed_z( glm::radians( 50.0f ), 16.0f / 9.0f, 0.1f ) );
            view.delta_time = 1.0f / 60.0f;
            view.light = sun;
            if( with_scene )
            {
                view.parameters.set( scene_source{ &gpu, indirect.get() } );
            }
            if( lod )
            {
                view.parameters.set( *lod );
            }
            if( !lights.empty() )
            {
                view.parameters.set( local_lights{ lights } );
            }
            if( !debug.empty() )
            {
                view.parameters.set( debug );
            }
            if( !picks.empty() )
            {
                view.parameters.set( picking{ .requests = picks } );
            }
            if( lens )
            {
                view.parameters.set( *lens );
            }
            if( outline )
            {
                view.parameters.set( *outline );
            }
            if( environment )
            {
                view.parameters.set( *environment );
            }
            if( preview )
            {
                view.parameters.set( *preview );
            }
            if( mesh_view )
            {
                view.parameters.set( *mesh_view );
            }
            if( probe_volumes )
            {
                view.parameters.set( *probe_volumes );
            }
            if( probe_readback != 0 )
            {
                view.parameters.set( ddgi_readback{ probe_readback } );
            }
            if( probe_bake.request != 0 )
            {
                view.parameters.set( probe_bake );
            }
            if( lightmap )
            {
                view.parameters.set( *lightmap );
            }
            if( lightmap_textures )
            {
                view.parameters.set( *lightmap_textures );
            }
            if( irradiance )
            {
                view.parameters.set( *irradiance );
            }
            if( capture )
            {
                view.parameters.set( *capture );
            }
            if( particles )
            {
                view.parameters.set( *particles );
            }
            view.parameters.set( ui::ui_overlay{ draws } );
            view.parameters.set( ui::world_ui_panels{ world_ui } );
            fake.log.clear();
            fake.last_constants.clear();
            fake.last_constant_buffers.clear();
            view_outputs outputs;
            const result<void> rendered = frame_renderer.render( *swap_chain, pipeline, view, &outputs );
            pipeline.publish_frame( outputs );   // フレームの終わり(アプリケーションは frame_outputs に)
            if( const pick_hits* hits = outputs.find<pick_hits>() )
            {
                pick_results.insert( pick_results.end(), hits->hits.begin(), hits->hits.end() );
            }
            if( const ddgi_snapshots* snapshots = outputs.find<ddgi_snapshots>() )
            {
                std::ranges::copy( snapshots->snapshots, std::back_inserter( probe_snapshots ) );
            }
            if( const ddgi_bake_results* bakes = outputs.find<ddgi_bake_results>() )
            {
                std::ranges::copy( bakes->results, std::back_inserter( probe_bakes ) );
            }
            if( lightmap_bake_results* baked = outputs.find<lightmap_bake_results>() )
            {
                std::ranges::move( baked->results, std::back_inserter( lightmap_results ) );
            }
            if( environment_capture_results* faces = outputs.find<environment_capture_results>() )
            {
                std::ranges::move( faces->faces, std::back_inserter( captured ) );
            }
            REQUIRE_MESSAGE( rendered, ( rendered ? std::string() : rendered.error().message ) );
            CHECK_MESSAGE( fake.errors.empty(), fake.errors.front() );
        }
    };

    // build() に渡された render_view を覚えておく(機能はユーザーと同じ方法で差し込む)
    class view_recorder final : public render_feature
    {
    public:
        view_recorder( std::vector<render_view>& views, const test::fake_device& device ) : m_views( views ), m_device( device ) {}
        void build( render_graph&, rg_blackboard& blackboard, const render_view& view ) override
        {
            m_views.push_back( view );
            motion_vectors = static_cast<bool>( blackboard.find( slots::motion_vectors ) );
            built_in_frame = built_in_frame && m_device.in_frame;
        }
        bool motion_vectors = false;
        bool built_in_frame = true;   // build() がいつも begin_frame() の後に呼ばれた

    private:
        std::vector<render_view>& m_views;
        const test::fake_device& m_device;
    };
}
