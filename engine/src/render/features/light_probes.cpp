// ne.light_probes(after_opaque。ne.lighting より前): ライトプローブ(DDGI。ne/render/light_probes.h)。
// view.parameters の light_probe_volumes のボリュームについて、render::light_probe_planner が決めたプローブを GPU でベイクする。
// 書くスロット: light_probes(プローブごとの値。並びは ne/interop/light_probes.h)、light_probe_index(索引: ボリューム・スロット・
// ワールドの格子・ブリックの表・粗い代わり)。ボリュームが無いフレームは書かない。読むスロット: scene_tlas_complete(任意。あれば ray.mode =
// automatic でレイでベイクする。無ければ 6 面を描くラスターで、太陽の影はベイク専用の影のマップを自分で持つ。どちらもメインの
// カメラによらない)。パラメータはベイクのしかたごとに raster.* / ray.*
//
// 部品(どれも機能が持ち、フレームの順に呼ぶ):
//   light_probe_buffers     : プローブと索引のバッファと、light_probes.upload
//   light_probe_shadow_map  : light_probes.shadow(ベイク専用の影のマップ。要るときだけ描く)
//   light_probe_bake_passes : ラスター light_probes.cull_* → light_probes.capture → light_probes.project、
//                             レイ light_probes.trace → light_probes.project
//   light_probe_readback_queue: light_probes.readback(light_probe_snapshots、light_probe_bake_results、外したブリックの値)
//   light_probe_static_tracker: gpu_scene から静的な物の変化を差分で読む
// 光(太陽・環境)は view から決め、planner がブリックごとにベイクしたときの光と比べる。環境マップの読み込み中はベイクしない。
// どのブリックを置くかはカメラの位置(view.camera.position)から決め、ブリックのファイルは light_probe_volumes::bricks で読み込む。
//
// ne.debug.light_probes(after_lighting など。scene_color と scene_depth の後): プローブの位置(ずれ込み)に、照度のマップの色の球を描く
// (まだ値が無いものは紫、物の中にあるものは灰色)。

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/common.h"
#include "render/features/light_probe_bake_passes.h"
#include "render/features/light_probe_buffers.h"
#include "render/features/light_probe_readback.h"
#include "render/features/light_probe_shadow.h"
#include "render/features/light_probe_statics.h"

#include "ne/render/environment.h"
#include "ne/render/light_probe_planner.h"
#include "ne/render/shadow_cascades.h"
#include "ne/render/slots.h"

#include "interop/light_probes.h"
#include "ne/interop/light_probes.h"

#include <algorithm>
#include <array>
#include <optional>
#include <string_view>

namespace ne::render::features
{
    namespace
    {
        constexpr u32 max_probes_limit = 1u << 16;   // ne.light_probes の max_probes の上限

        // ベイクに使う光。環境マップを読み込んでいる間は決めない(読み終わってから比べる。起動のたびにベイクし直さない)
        std::optional<light_probe_lighting> current_lighting( const render_view& view )
        {
            light_probe_lighting lighting{ .sun_direction = glm::normalize( view.light.direction ),
                                           .sun_illuminance = view.light.illuminance,
                                           .sky_ambient = view.light.sky_ambient,
                                           .ground_ambient = view.light.ground_ambient };
            if( const environment_lighting* environment = view.parameters.find<environment_lighting>() )
            {
                const environment_layer& layer = environment->lighting;
                if( layer.environment.loading() )
                {
                    return std::nullopt;
                }
                if( const gpu_environment* gpu = layer.environment.get() )
                {
                    lighting.environment = gpu->id;
                    lighting.environment_intensity = layer.intensity;
                    lighting.environment_rotation = layer.rotation;
                }
            }
            return lighting;
        }

        class light_probes_feature final : public render_feature
        {
        public:
            light_probes_feature( rhi::device& device, light_probe_bake_passes bake, shadow_casters shadow )
                : m_buffers( device ), m_bake( std::move( bake ) ), m_shadow( std::move( shadow ) ), m_readback( device )
            {
            }

            void parameters( parameter_list& list ) override
            {
                list.add( "max_probes", m_settings.max_probes, light_probe_brick_probes, max_probes_limit );
                list.add( "min_spacing", m_settings.min_spacing, 0.05f, 100.0f );
                list.add( "stream_distance", m_settings.stream_distance, 1.0f, 100000.0f );
                list.add( "unload_ratio", m_settings.unload_ratio, 1.0f, 4.0f );
                list.add( "fade_time", m_settings.fade_time, 0.0f, 10.0f );

                list.add( "hysteresis", m_settings.hysteresis, 0.0f, 0.99f );
                list.add( "cache_bytes", m_settings.cache_bytes, 0u, 1u << 30 );
                list.add( "bake_slot_ratio", m_settings.bake_slot_ratio, 0.05f, 1.0f );
                list.add( "settle_frames", m_settings.settle_frames, 0u, 600u );
                list.add( "bounces", m_settings.bounces, 1u, 8u );
                list.add( "relocation_passes", m_settings.relocation_passes, 0u, 8u );

                list.add( "influence_distance", m_settings.influence_distance, 0.0f, 100.0f );
                list.add( "normal_bias", m_settings.normal_bias, 0.0f, 2.0f );
                list.add( "view_bias", m_settings.view_bias, 0.0f, 2.0f );
                list.add( "raster.max_updates", m_bake_settings.raster.max_updates, 0u, shader::max_light_probe_updates );
                list.add( "raster.face_size", m_bake_settings.raster.face_size, shader::light_probe_reduced_size, 128u );
                list.add( "raster.shadow_resolution", m_bake_settings.raster.shadow_resolution, 256u, 8192u );
                list.add( "raster.shadow_margin", m_bake_settings.raster.shadow_margin, 0.0f, 1000.0f );
                static constexpr std::array<std::string_view, 2> ray_modes = { "auto", "off" };
                list.add( "ray.mode", m_bake_settings.ray.mode, ray_modes );
                list.add( "ray.max_updates", m_bake_settings.ray.max_updates, 0u, shader::max_light_probe_updates );
                list.add( "ray.rays_per_block", m_bake_settings.ray.rays_per_block, 1u, shader::light_probe_max_rays_per_block );
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                m_readback.collect( m_planner );
                const scene_source source = view.parameters.get<scene_source>();
                const light_probe_volumes* volumes = view.parameters.find<light_probe_volumes>();
                if( !source.scene || !source.indirect || !volumes || volumes->volumes.empty() )
                {
                    return;
                }
                // レイでベイクするか(静的な物の BLAS がそろっていないフレームはラスター。入っていない物が映らないまま残らないように)
                const rg_acceleration_structure tlas = m_bake_settings.ray.mode == light_probe_ray_tracing::automatic && m_bake.can_trace()
                                                           ? blackboard.find( slots::scene_tlas_complete )
                                                           : rg_acceleration_structure{};
                light_probe_raster_settings raster = m_bake_settings.raster;
                // 射影は face_size を light_probe_reduced_size の区画にまとめる
                raster.face_size = std::max( raster.face_size / shader::light_probe_reduced_size, 1u ) * shader::light_probe_reduced_size;
                light_probe_settings settings = m_settings;
                settings.max_updates = std::min( tlas ? m_bake_settings.ray.max_updates : raster.max_updates, shader::max_light_probe_updates );
                const result<bool> recreated = m_buffers.ensure_probes( settings.slot_count() );
                if( !recreated )
                {
                    graph.error( recreated.error().message );
                    return;
                }
                if( *recreated )
                {
                    m_planner.invalidate();   // 中身は新しい(未定義の)バッファ
                }
                if( const light_probe_bake* bake = view.parameters.find<light_probe_bake>(); bake && bake->request != 0 && bake->request != m_bake_request )
                {
                    m_bake_request = bake->request;
                    m_planner.full_bake().start( bake->request, bake->key );
                }
                if( const light_probe_invalidations* invalidations = view.parameters.find<light_probe_invalidations>() )
                {
                    for( const light_probe_region& r : invalidations->regions )
                    {
                        m_planner.invalidate_region( r.center, r.radius );
                    }
                }
                const light_probe_static_tracker::changes statics = m_statics.update( *source.scene, settings.settle_frames );
                if( statics.any() )
                {
                    m_shadow.invalidate();
                }
                m_planner.plan( volumes->volumes,
                                { .statics_reset = statics.reset,
                                  .statics_removed = statics.removed,
                                  .statics_added = statics.added,
                                  .statics_settled = statics.settled,
                                  .lighting = current_lighting( view ),
                                  .camera = view.camera.position,
                                  .delta_time = view.delta_time,
                                  .bricks = volumes->bricks },
                                settings );
                if( m_planner.records().empty() )
                {
                    m_readback.report_bake_without_pass( m_planner );
                    return;
                }
                if( auto ready = m_buffers.ensure_index( m_planner.index().size() ); !ready )
                {
                    graph.error( ready.error().message );
                    return;
                }

                const light_probe_buffers::imported buffers = m_buffers.add_upload( graph, m_planner );
                rg_buffer probes = buffers.probes;
                if( !m_planner.updates().empty() && tlas )
                {
                    probes = m_bake.add_traced( graph, view, source, m_planner.updates(), buffers.index, probes,
                                                { .tlas = tlas, .rays_per_block = m_bake_settings.ray.rays_per_block, .frame = m_trace_frame++ } );
                }
                else if( !m_planner.updates().empty() )
                {
                    probes = m_bake.add_raster( graph, view, source, m_planner.updates(), buffers.index, probes,
                                                { .shadow = m_shadow.add( graph, view, source, m_planner.resident_bounds(), raster ),
                                                  .face_size = raster.face_size } );
                }
                const light_probe_readback* readback = view.parameters.find<light_probe_readback>();
                m_readback.add_pass( graph, probes, m_planner, readback ? readback->request : 0 );
                blackboard.set( slots::light_probes, probes );
                blackboard.set( slots::light_probe_index, buffers.index );
            }

            void publish( view_outputs& outputs ) override { m_readback.publish( outputs ); }

        private:
            light_probe_settings m_settings;
            light_probe_bake_settings m_bake_settings;
            light_probe_planner m_planner;
            light_probe_buffers m_buffers;
            light_probe_bake_passes m_bake;
            light_probe_shadow_map m_shadow;
            light_probe_static_tracker m_statics;
            light_probe_readback_queue m_readback;
            u64 m_bake_request = 0;                          // 最後に始めた全体のベイク
            u32 m_trace_frame = 0;                           // レイのベイクの回数(区画の中の向きを散らす)
        };

        class debug_light_probes_feature final : public render_feature
        {
        public:
            debug_light_probes_feature( rhi::device& device, const graphics_shaders& shaders )
                : m_pipelines( device, shaders,
                               { .depth_format = rhi::format::d32_float, .cull = rhi::cull_mode::none, .depth_test = true, .debug_name = "ne.debug.light_probes" } )
            {
            }

            void parameters( parameter_list& list ) override
            {
                list.add( "radius", m_radius, 0.01f, 2.0f );
                list.add( "exposure", m_exposure, 0.0f, 16.0f );
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& ) override
            {
                const rg_buffer probes = blackboard.find( slots::light_probes );
                const rg_buffer volumes = blackboard.find( slots::light_probe_index );
                if( !probes || !volumes )
                {
                    return;
                }
                // 描く数は ne.light_probes の max_probes の上限(スロットの外と空いたスロットの分は、頂点シェーダーが画面の外に置く)
                constexpr u32 count = max_probes_limit;
                const rg_texture color = blackboard.get( slots::scene_color );
                const rg_texture depth = blackboard.get( slots::scene_depth );
                if( !color || !depth )
                {
                    return;
                }
                const rhi::pipeline_handle pipeline = m_pipelines.get( graph, graph.desc( color ).format );
                if( !pipeline )
                {
                    return;
                }
                struct pass_data
                {
                    rg_buffer probes;
                    rg_buffer volumes;
                };
                graph.add_pass<pass_data>(
                    "debug.light_probes", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        d.probes = builder.read( probes );
                        d.volumes = builder.read( volumes );
                        builder.color_target( color, rhi::load_op::load );
                        builder.depth_target( depth, { .load = rhi::load_op::load, .read_only = true } );
                    },
                    [ pipeline, count, radius = m_radius, exposure = m_exposure ]( const pass_data& d, rg_context& context ) {
                        rhi::command_context& commands = context.commands();
                        commands.set_pipeline( pipeline );
                        commands.set_constants( shader::light_probe_debug_constants{
                            .light_probes = context.bindless( d.probes ), .light_probe_index = context.bindless( d.volumes ), .radius = radius, .exposure = exposure } );
                        commands.draw( 6, count );
                    } );
            }

        private:
            format_pipelines m_pipelines;
            float m_radius = 0.15f;
            float m_exposure = 1.0f;
        };
    }

    static feature_result create_light_probes( const feature_context& context )
    {
        auto capture = context.create_graphics_pipeline( "ne.light_probe_capture.vs", "ne.light_probe_capture.ps",
                                                         { .render_target_formats = { light_probe_bake_passes::capture_format },
                                                           .depth_format = rhi::format::d32_float,
                                                           .cull = rhi::cull_mode::none,   // 裏面は黒で描く(壁の中のプローブ)
                                                           .depth_test = true,
                                                           .depth_write = true,
                                                           .debug_name = "ne.light_probes.capture" } );
        if( !capture )
        {
            return capture.error();
        }
        auto project_pipeline = context.create_compute_pipeline( "ne.light_probe_project.cs" );
        if( !project_pipeline )
        {
            return project_pipeline.error();
        }
        // レイのベイク(シェーダーモデル 6.5 のシェーダーは、DXR 1.1 に対応しているときだけ作る)
        rhi::unique_pipeline trace;
        rhi::unique_pipeline project_rays;
        if( context.device.caps().inline_raytracing() )
        {
            auto created_trace = context.create_compute_pipeline( "ne.light_probe_trace.cs" );
            if( !created_trace )
            {
                return created_trace.error();
            }
            auto created_project = context.create_compute_pipeline( "ne.light_probe_project_rays.cs" );
            if( !created_project )
            {
                return created_project.error();
            }
            trace = std::move( created_trace ).value();
            project_rays = std::move( created_project ).value();
        }
        auto shadow = shadow_casters::load( context );
        if( !shadow )
        {
            return shadow.error();
        }
        const shadow_settings bias;   // 深度のバイアスは太陽の影の既定と同じ
        if( auto created = shadow->create( context.device, { .depth_format = rhi::format::d32_float,
                                                             .depth_test = true,
                                                             .depth_write = true,
                                                             .depth_clip = false,   // 光源の手前の遮蔽物も深度 1 に押し込む
                                                             .depth_bias = bias.depth_bias,
                                                             .slope_scaled_depth_bias = bias.slope_scaled_depth_bias,
                                                             .debug_name = "ne.light_probes.shadow" } );
            !created )
        {
            return created.error();
        }
        return std::make_unique<light_probes_feature>(
            context.device,
            light_probe_bake_passes( std::move( capture ).value(), std::move( project_pipeline ).value(), std::move( trace ), std::move( project_rays ) ),
            std::move( shadow ).value() );
    }

    static feature_result create_debug_light_probes( const feature_context& context )
    {
        auto shaders = context.load_graphics_shaders( "ne.light_probe_debug.vs", "ne.light_probe_debug.ps" );
        if( !shaders )
        {
            return shaders.error();
        }
        return std::make_unique<debug_light_probes_feature>( context.device, shaders.value() );
    }
}

namespace ne::render
{
    const feature_type builtin::light_probes{ "ne.light_probes", &features::create_light_probes, { render_phase::after_opaque } };
    const feature_type builtin::debug_light_probes{ "ne.debug.light_probes", &features::create_debug_light_probes, { render_phase::after_lighting, render_phase::post_process, render_phase::output } };
}
