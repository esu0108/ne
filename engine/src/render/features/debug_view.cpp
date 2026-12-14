// ne.debug.*(post_process など): スロットの中身を scene_color に描いて確認する(デバッグ用)。
//   ne.debug.ambient_occlusion: ambient_occlusion を灰色で描く
//   ne.debug.motion_vectors   : motion_vectors の大きさを色で描く(赤 = 横、緑 = 縦。16 ピクセルで最大。止まっている所は黒)
//   ne.debug.light_clusters   : ピクセルのクラスタの光の数を、scene_color に色で重ねる(light_clusters が無ければ何もしない)
//   ne.debug.circle_of_confusion: カメラのレンズ(camera_lens)の錯乱円の大きさを色で描く(手前は青、ピントは緑、奥は橙。
//                               full_radius ピクセルで一番濃い。レンズが無いか、ぼけないレンズなら何もしない)
//   ne.debug.reflections      : ne.reflections の結果と途中を描く(mode = final: 放射輝度 × 重み、weight: 重み、raw: ノイズ除去の前、
//                               temporal: 時間方向の後、hit_distance: 当たった距離、history: 履歴の長さ、source: 画面内は緑・DXR は橙・
//                               空は灰色)。読むスロットが無ければ何もしない
//   ne.debug.raytrace         : カメラから 1 ピクセル 1 本のレイを scene_tlas に飛ばし、当たった面を描く(mode = surface: 基本色、
//                               faces: DXR の表は緑・裏は赤)。DXR 1.1 に対応していないか、scene_tlas が無ければ何もしない
// 読むスロット: 表示するスロット、scene_color(大きさと形式。light_clusters と circle_of_confusion は色も)、
//               scene_depth(light_clusters、circle_of_confusion)、scene_tlas と常駐描画シーン(raytrace)
// 書くスロット: scene_color(新しいテクスチャ)

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/common.h"

#include "ne/render/depth_of_field.h"
#include "ne/render/gpu_scene.h"
#include "ne/render/scene_raytracing.h"
#include "ne/render/slots.h"

#include "interop/debug_view.h"
#include "interop/depth_of_field.h"
#include "interop/light_clusters.h"
#include "interop/raytrace_debug.h"
#include "ne/interop/light_clusters.h"

#include <array>
#include <optional>
#include <string_view>

namespace ne::render::features
{
    namespace
    {
        // デバッグの表示を書く先: scene_color と同じ大きさ・形式の新しいテクスチャ
        rg_texture create_debug_target( rg_builder& builder, const rg_texture_desc& color )
        {
            return builder.write(
                builder.create_texture( "scene_color.debug", { .width = color.width, .height = color.height, .format = color.format } ) );
        }

        // スロット 1 つを読んで描く
        class debug_view_feature final : public render_feature
        {
        public:
            debug_view_feature( rhi::unique_pipeline pipeline, const rg_slot<rg_texture>& source )
                : m_pipeline( std::move( pipeline ) ), m_source( source )
            {
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& ) override
            {
                const rg_texture color = blackboard.get( slots::scene_color );
                // 任意のスロットは、書かれていなければ描かない(既定値で塗ったものを描いても意味がない)
                const rg_texture source = m_source.optional ? blackboard.find( m_source ) : blackboard.get( m_source );
                if( !color || !source )
                {
                    return;
                }
                const rg_texture_desc desc = graph.desc( color );
                struct pass_data
                {
                    rg_texture source;
                    rg_texture out;
                };
                const pass_data& data = graph.add_pass<pass_data>(
                    "debug.view", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        d.source = builder.read( source );
                        d.out = create_debug_target( builder, desc );
                    },
                    [ pipeline = m_pipeline.get() ]( const pass_data& d, rg_context& context ) {
                        const rg_texture_desc& size = context.desc( d.out );
                        const shader::debug_constants constants{ .source = context.bindless( d.source ), .width = size.width, .height = size.height };
                        dispatch_pixels( bind_compute( context, pipeline, constants, { context.uav( d.out ) } ), size.width, size.height,
                                         shader::debug_group_size );
                    } );
                blackboard.set( slots::scene_color, data.out );
            }

        private:
            rhi::unique_pipeline m_pipeline;
            rg_slot<rg_texture> m_source;
        };

        // ne.reflections の結果(specular_reflection)と途中(reflection_trace / reflection_temporal / reflection_source)を描く
        class reflections_debug_feature final : public render_feature
        {
        public:
            explicit reflections_debug_feature( rhi::unique_pipeline pipeline ) : m_pipeline( std::move( pipeline ) ) {}

            void parameters( parameter_list& list ) override
            {
                // 並びは shader::reflections_debug_* と同じ
                static constexpr std::array<std::string_view, 7> names = { "final", "weight", "raw", "temporal", "hit_distance", "history",
                                                                          "source" };
                list.add( "mode", m_mode, names );
                list.add( "max_distance", m_max_distance, 1.0f, 10000.0f );   // hit_distance: これで一番赤い
                list.add( "history_limit", m_history_limit, 1.0f, 64.0f );     // history: これで白
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& ) override
            {
                const rg_texture color = blackboard.get( slots::scene_color );
                const rg_texture source = blackboard.find( source_slot() );
                if( !color || !source )
                {
                    return;
                }
                const rg_texture_desc desc = graph.desc( color );
                struct pass_data
                {
                    rg_texture source;
                    rg_texture out;
                };
                const pass_data& data = graph.add_pass<pass_data>(
                    "debug.reflections", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        d.source = builder.read( source );
                        d.out = create_debug_target( builder, desc );
                    },
                    [ pipeline = m_pipeline.get(), selected = static_cast<u32>( m_mode ), far = m_max_distance,
                      limit = m_history_limit ]( const pass_data& d, rg_context& context ) {
                        const rg_texture_desc& size = context.desc( d.out );
                        const shader::reflections_debug_constants constants{ .source = context.bindless( d.source ),
                                                                             .width = size.width,
                                                                             .height = size.height,
                                                                             .mode = selected,
                                                                             .max_distance = far,
                                                                             .history_limit = limit };
                        dispatch_pixels( bind_compute( context, pipeline, constants, { context.uav( d.out ) } ), size.width, size.height,
                                         shader::debug_group_size );
                    } );
                blackboard.set( slots::scene_color, data.out );
            }

        private:
            enum class mode : u8
            {
                final_color,
                weight,
                raw,
                temporal,
                hit_distance,
                history,
                source,
            };

            const rg_slot<rg_texture>& source_slot() const
            {
                switch( m_mode )
                {
                case mode::raw:
                case mode::hit_distance:
                    return slots::reflection_trace;
                case mode::temporal:
                case mode::history:
                    return slots::reflection_temporal;
                case mode::source:
                    return slots::reflection_source;
                case mode::final_color:
                case mode::weight:
                    break;
                }
                return slots::specular_reflection;
            }

            rhi::unique_pipeline m_pipeline;
            mode m_mode = mode::final_color;
            float m_max_distance = 200.0f;
            float m_history_limit = 16.0f;
        };

        // クラスタの光の数を重ねる
        class light_cluster_debug_feature final : public render_feature
        {
        public:
            explicit light_cluster_debug_feature( rhi::unique_pipeline pipeline ) : m_pipeline( std::move( pipeline ) ) {}

            void parameters( parameter_list& list ) override
            {
                list.add( "full_count", m_full_count, 1.0f, static_cast<float>( shader::max_lights_per_cluster ) );   // 一番濃い色の光の数
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& ) override
            {
                const rg_buffer clusters = blackboard.find( slots::light_clusters );
                if( !clusters )
                {
                    return;   // 光が無い
                }
                const rg_texture color = blackboard.get( slots::scene_color );
                const rg_texture depth = blackboard.get( slots::scene_depth );
                if( !color || !depth )
                {
                    return;
                }
                const rg_texture_desc desc = graph.desc( color );
                struct pass_data
                {
                    rg_buffer clusters;
                    rg_texture depth, color, out;
                };
                const pass_data& data = graph.add_pass<pass_data>(
                    "debug.light_clusters", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        d.clusters = builder.read( clusters );
                        d.depth = builder.read( depth );
                        d.color = builder.read( color );
                        d.out = create_debug_target( builder, desc );
                    },
                    [ pipeline = m_pipeline.get(), full = m_full_count ]( const pass_data& d, rg_context& context ) {
                        const rg_texture_desc& size = context.desc( d.out );
                        const shader::light_cluster_debug_constants constants{ .clusters = context.bindless( d.clusters ),
                                                                               .depth = context.bindless( d.depth ),
                                                                               .color_in = context.bindless( d.color ),
                                                                               .width = size.width,
                                                                               .height = size.height,
                                                                               .full_count = full };
                        dispatch_pixels( bind_compute( context, pipeline, constants, { context.uav( d.out ) } ), size.width, size.height,
                                         shader::light_cluster_debug_group_size );
                    } );
                blackboard.set( slots::scene_color, data.out );
            }

        private:
            rhi::unique_pipeline m_pipeline;
            float m_full_count = 16.0f;
        };

        // 錯乱円の大きさを色で描く(depth_of_field.hlsl の debug_circle_of_confusion_cs)
        class circle_of_confusion_debug_feature final : public render_feature
        {
        public:
            explicit circle_of_confusion_debug_feature( rhi::unique_pipeline pipeline ) : m_pipeline( std::move( pipeline ) ) {}

            void parameters( parameter_list& list ) override
            {
                list.add( "full_radius", m_full_radius, 1.0f, 256.0f );   // 一番濃い色の半径(ピクセル)
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const rg_texture color = blackboard.get( slots::scene_color );
                const rg_texture depth = blackboard.get( slots::scene_depth );
                const camera_lens* lens = view.parameters.find<camera_lens>();
                if( !color || !depth || !lens )
                {
                    return;
                }
                const rg_texture_desc desc = graph.desc( color );
                const std::optional<circle_of_confusion> coc = circle_of_confusion::of( *lens, view.camera, desc.height );
                if( !coc )
                {
                    return;
                }
                const shader::dof_frame frame = { .coc_scale = coc->scale,
                                                  .focus_ratio = coc->focus_ratio,
                                                  .max_radius = m_full_radius,
                                                  .rings = 0,
                                                  .blades = 0,
                                                  .blade_rotation = 0.0f,
                                                  .pad0 = 0.0f,
                                                  .pad1 = 0.0f };
                struct pass_data
                {
                    rg_texture color, depth, out;
                };
                const pass_data& data = graph.add_pass<pass_data>(
                    "debug.circle_of_confusion", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        d.color = builder.read( color );
                        d.depth = builder.read( depth );
                        d.out = create_debug_target( builder, desc );
                    },
                    [ pipeline = m_pipeline.get(), frame ]( const pass_data& d, rg_context& context ) {
                        const rg_texture_desc& size = context.desc( d.out );
                        const shader::dof_constants constants{ .color = context.bindless( d.color ),
                                                               .depth = context.bindless( d.depth ),
                                                               .half_color = shader::invalid_index,
                                                               .tiles = shader::invalid_index,
                                                               .neighbors = shader::invalid_index,
                                                               .far_layer = shader::invalid_index,
                                                               .near_layer = shader::invalid_index,
                                                               .width = size.width,
                                                               .height = size.height,
                                                               .half_width = 0,
                                                               .half_height = 0,
                                                               .tiles_x = 0,
                                                               .tiles_y = 0 };
                        rhi::command_context& commands = bind_compute( context, pipeline, constants, { context.uav( d.out ) } );
                        commands.set_constant_buffer( frame );
                        dispatch_pixels( commands, size.width, size.height, shader::dof_group_size );
                    } );
                blackboard.set( slots::scene_color, data.out );
            }

        private:
            rhi::unique_pipeline m_pipeline;
            float m_full_radius = 32.0f;
        };

        // シーンの TLAS にレイを飛ばして当たった面を描く(raytrace_debug.hlsl)
        class raytrace_debug_feature final : public render_feature
        {
        public:
            enum class mode : u32
            {
                surface = shader::raytrace_debug_surface,
                faces = shader::raytrace_debug_faces,
            };

            explicit raytrace_debug_feature( rhi::unique_pipeline pipeline ) : m_pipeline( std::move( pipeline ) ) {}

            void parameters( parameter_list& list ) override
            {
                static constexpr std::array<std::string_view, 2> names = { "surface", "faces" };
                list.add( "mode", m_mode, names );
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const gpu_scene* gpu = view.parameters.get<scene_source>().scene;
                const rg_acceleration_structure tlas = blackboard.find( slots::scene_tlas );
                if( !m_pipeline || !gpu || !tlas )
                {
                    return;
                }
                const rg_texture color = blackboard.get( slots::scene_color );
                if( !color )
                {
                    return;
                }
                const rg_texture_desc desc = graph.desc( color );
                struct pass_data
                {
                    rg_raytracing_scene scene;
                    rg_texture out;
                };
                const pass_data& data = graph.add_pass<pass_data>(
                    "debug.raytrace", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        d.scene = rg_raytracing_scene::read( builder, graph, *gpu, tlas );
                        d.out = create_debug_target( builder, desc );
                    },
                    [ pipeline = m_pipeline.get(), selected = m_mode ]( const pass_data& d, rg_context& context ) {
                        const rg_texture_desc& size = context.desc( d.out );
                        const shader::raytrace_debug_constants constants{
                            .scene = d.scene.bind( context ), .width = size.width, .height = size.height, .mode = static_cast<u32>( selected ) };
                        rhi::command_context& commands = bind_compute( context, pipeline, constants, { context.uav( d.out ) } );
                        dispatch_pixels( commands, size.width, size.height, shader::raytrace_debug_group_size );
                    } );
                blackboard.set( slots::scene_color, data.out );
            }

        private:
            rhi::unique_pipeline m_pipeline;   // DXR 1.1 に対応していなければ無い
            mode m_mode = mode::surface;
        };

        feature_result create_debug_view( const feature_context& context, std::string_view shader_name, const rg_slot<rg_texture>& source )
        {
            auto pipeline = context.create_compute_pipeline( shader_name );
            if( !pipeline )
            {
                return pipeline.error();
            }
            return std::make_unique<debug_view_feature>( std::move( pipeline ).value(), source );
        }
    }

    static feature_result create_debug_ambient_occlusion( const feature_context& context )
    {
        return create_debug_view( context, "ne.debug_ambient_occlusion.cs", slots::ambient_occlusion );
    }

    static feature_result create_debug_motion_vectors( const feature_context& context )
    {
        return create_debug_view( context, "ne.debug_motion_vectors.cs", slots::motion_vectors );
    }

    static feature_result create_debug_reflections( const feature_context& context )
    {
        auto pipeline = context.create_compute_pipeline( "ne.debug_reflections.cs" );
        if( !pipeline )
        {
            return pipeline.error();
        }
        return std::make_unique<reflections_debug_feature>( std::move( pipeline ).value() );
    }

    static feature_result create_debug_light_clusters( const feature_context& context )
    {
        auto pipeline = context.create_compute_pipeline( "ne.debug_light_clusters.cs" );
        if( !pipeline )
        {
            return pipeline.error();
        }
        return std::make_unique<light_cluster_debug_feature>( std::move( pipeline ).value() );
    }

    static feature_result create_debug_circle_of_confusion( const feature_context& context )
    {
        auto pipeline = context.create_compute_pipeline( "ne.debug_circle_of_confusion.cs" );
        if( !pipeline )
        {
            return pipeline.error();
        }
        return std::make_unique<circle_of_confusion_debug_feature>( std::move( pipeline ).value() );
    }

    static feature_result create_debug_raytrace( const feature_context& context )
    {
        if( !context.device.caps().inline_raytracing() )
        {
            return std::make_unique<raytrace_debug_feature>( rhi::unique_pipeline{} );   // シェーダーモデル 6.5 のシェーダーを作らない
        }
        auto pipeline = context.create_compute_pipeline( "ne.debug_raytrace.cs" );
        if( !pipeline )
        {
            return pipeline.error();
        }
        return std::make_unique<raytrace_debug_feature>( std::move( pipeline ).value() );
    }
}

namespace ne::render
{
    const feature_type builtin::debug_ambient_occlusion{ "ne.debug.ambient_occlusion", &features::create_debug_ambient_occlusion, { render_phase::after_lighting, render_phase::post_process, render_phase::output } };
    const feature_type builtin::debug_motion_vectors{ "ne.debug.motion_vectors", &features::create_debug_motion_vectors, { render_phase::after_lighting, render_phase::post_process, render_phase::output } };
    const feature_type builtin::debug_light_clusters{ "ne.debug.light_clusters", &features::create_debug_light_clusters, { render_phase::after_lighting, render_phase::post_process, render_phase::output } };
    const feature_type builtin::debug_circle_of_confusion{ "ne.debug.circle_of_confusion", &features::create_debug_circle_of_confusion, { render_phase::after_lighting, render_phase::post_process, render_phase::output } };
    const feature_type builtin::debug_reflections{ "ne.debug.reflections", &features::create_debug_reflections, { render_phase::after_lighting, render_phase::post_process, render_phase::output } };
    const feature_type builtin::debug_raytrace{ "ne.debug.raytrace", &features::create_debug_raytrace, { render_phase::after_lighting, render_phase::post_process, render_phase::output } };
}
