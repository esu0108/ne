// ne.lighting(lighting): GBufferと深度から、平行光源1つ・点光源とスポットライト・環境光の
// ライティングを compute で求める。view.parameters の environment_lighting の環境が読み終わっていれば、環境光は IBL
// (無ければ render_view::light の半球の環境光)。何も描かれていない所は入力の色のまま(背景は ne.environment_background・
// ne.atmosphere など後の機能が描く)。光の値の準備は lighting_common.h(ne.forward と共有)。
// スペキュラの環境光の BRDF は共通の表(feature_context::brdf_lut()。ほかの機能と 1 つを共有する)を使う。
// 読むスロット: gbuffer_a / gbuffer_b / gbuffer_c / gbuffer_d、scene_depth、scene_color、ambient_occlusion(任意)、
//             directional_shadow + shadow_cascades(任意。無ければ影なし)、light_clusters(任意。無ければ点光源・スポットライトなし)、
//             local_shadows + local_shadow_atlas(任意。無ければ点光源・スポットライトの影なし)、
//             ddgi + ddgi_index(任意。あればディフューズの環境光をピクセルごとにプローブから補間する)、
//             specular_reflection(任意。あればスペキュラの環境光にレイの反射を混ぜる。ne.reflections)、
//             irradiance_volumes(任意。あればライトマップの無いピクセルのディフューズの環境光を、ボリュームの中ではそこから読む)
// 書くスロット: scene_color(入力に光を加えた新しいテクスチャ)

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/common.h"

#include "render/features/lighting_common.h"

#include "ne/render/slots.h"

#include "interop/lighting.h"

#include <optional>

namespace ne::render::features
{
    namespace
    {
        shader::lighting_frame make_frame( const render_view& view, u32 brdf_lut )
        {
            shader::lighting_frame frame = {};
            frame.light_direction = glm::normalize( view.light.direction );
            frame.light_illuminance = view.light.illuminance;
            frame.specular_reflection = shader::invalid_index;   // パスの中で設定する
            frame.irradiance_volumes = shader::invalid_index;
            frame.environment = make_environment_light( view, brdf_lut );
            return frame;
        }

        // 読むスロット(影と点光源の影は、組がそろっているときだけ)
        struct lighting_inputs
        {
            rg_texture a, b, c, d, depth, color_in, ao;
            rg_texture shadow_map;
            rg_buffer shadow_cascades;
            rg_buffer clusters;
            rg_buffer local_shadows;
            rg_texture local_shadow_atlas;
            rg_buffer probes;
            rg_buffer probe_index;
            rg_texture reflection;
            rg_buffer irradiance_volumes;

            static std::optional<lighting_inputs> from( rg_blackboard& blackboard )
            {
                lighting_inputs in{ .a = blackboard.get( slots::gbuffer_a ),
                                    .b = blackboard.get( slots::gbuffer_b ),
                                    .c = blackboard.get( slots::gbuffer_c ),
                                    .d = blackboard.get( slots::gbuffer_d ),
                                    .depth = blackboard.get( slots::scene_depth ),
                                    .color_in = blackboard.get( slots::scene_color ),
                                    .ao = blackboard.get( slots::ambient_occlusion ) };
                if( !in.a || !in.b || !in.c || !in.d || !in.depth || !in.color_in || !in.ao )
                {
                    return std::nullopt;   // エラーはブラックボードが記録している
                }
                in.shadow_map = blackboard.find( slots::directional_shadow );
                in.shadow_cascades = blackboard.find( slots::shadow_cascades );
                if( !in.shadow_map || !in.shadow_cascades )
                {
                    in.shadow_map = {};
                    in.shadow_cascades = {};
                }
                in.clusters = blackboard.find( slots::light_clusters );
                in.local_shadows = blackboard.find( slots::local_shadows );
                in.local_shadow_atlas = blackboard.find( slots::local_shadow_atlas );
                if( !in.local_shadows || !in.local_shadow_atlas || !in.clusters )
                {
                    in.local_shadows = {};
                    in.local_shadow_atlas = {};
                }
                in.probes = blackboard.find( slots::ddgi );
                in.probe_index = blackboard.find( slots::ddgi_index );
                if( !in.probes || !in.probe_index )
                {
                    in.probes = {};
                    in.probe_index = {};
                }
                in.reflection = blackboard.find( slots::specular_reflection );
                in.irradiance_volumes = blackboard.find( slots::irradiance_volumes );
                return in;
            }
        };

        // パスが読む(rg_builder で宣言した)リソースと、書く scene_color
        struct pass_data
        {
            lighting_inputs in;
            rg_texture color_out;
        };

        lighting_inputs declare_reads( rg_builder& builder, const lighting_inputs& in )
        {
            lighting_inputs d{ .a = builder.read( in.a ),
                               .b = builder.read( in.b ),
                               .c = builder.read( in.c ),
                               .d = builder.read( in.d ),
                               .depth = builder.read( in.depth ),
                               .color_in = builder.read( in.color_in ),
                               .ao = builder.read( in.ao ) };
            if( in.shadow_map )
            {
                d.shadow_map = builder.read( in.shadow_map );
                d.shadow_cascades = builder.read( in.shadow_cascades );
            }
            if( in.clusters )
            {
                d.clusters = builder.read( in.clusters );
            }
            if( in.local_shadows )
            {
                d.local_shadows = builder.read( in.local_shadows );
                d.local_shadow_atlas = builder.read( in.local_shadow_atlas );
            }
            if( in.probes )
            {
                d.probes = builder.read( in.probes );
                d.probe_index = builder.read( in.probe_index );
            }
            if( in.reflection )
            {
                d.reflection = builder.read( in.reflection );
            }
            if( in.irradiance_volumes )
            {
                d.irradiance_volumes = builder.read( in.irradiance_volumes );
            }
            return d;
        }

        shader::lighting_constants make_constants( const pass_data& d, rg_context& context )
        {
            const rg_texture_desc& size = context.desc( d.color_out );
            const auto optional_index = [ & ]( auto resource ) { return resource ? context.bindless( resource ) : shader::invalid_index; };
            return {
                .gbuffer_a = context.bindless( d.in.a ),
                .gbuffer_b = context.bindless( d.in.b ),
                .gbuffer_c = context.bindless( d.in.c ),
                .gbuffer_d = context.bindless( d.in.d ),
                .depth = context.bindless( d.in.depth ),
                .ambient_occlusion = context.bindless( d.in.ao ),
                .color_in = context.bindless( d.in.color_in ),
                .width = size.width,
                .height = size.height,
                .shadow_cascades = optional_index( d.in.shadow_cascades ),
                .shadow_map = optional_index( d.in.shadow_map ),
                .light_clusters = optional_index( d.in.clusters ),
                .local_shadows = optional_index( d.in.local_shadows ),
                .local_shadow_atlas = optional_index( d.in.local_shadow_atlas ),
                .ddgi = optional_index( d.in.probes ),
                .ddgi_index = optional_index( d.in.probe_index ),
            };
        }

        class lighting_feature final : public render_feature
        {
        public:
            lighting_feature( rhi::unique_pipeline pipeline, shared_texture brdf_lut )
                : m_pipeline( std::move( pipeline ) ), m_brdf_lut( std::move( brdf_lut ) )
            {
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const std::optional<lighting_inputs> inputs = lighting_inputs::from( blackboard );
                if( !inputs )
                {
                    return;
                }
                const rg_texture_desc& input = graph.desc( inputs->color_in );
                const pass_data& data = graph.add_pass<pass_data>(
                    "lighting", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        d.in = declare_reads( builder, *inputs );
                        d.color_out = builder.write( builder.create_texture(
                            "scene_color.lit",
                            { .width = input.width, .height = input.height, .format = input.format, .clear_color = input.clear_color } ) );
                    },
                    [ pipeline = m_pipeline.get(), frame = make_frame( view, m_brdf_lut.bindless ) ]( const pass_data& d, rg_context& context ) {
                        const shader::lighting_constants constants = make_constants( d, context );
                        shader::lighting_frame bound = frame;
                        bound.specular_reflection = d.in.reflection ? context.bindless( d.in.reflection ) : shader::invalid_index;
                        bound.irradiance_volumes = d.in.irradiance_volumes ? context.bindless( d.in.irradiance_volumes ) : shader::invalid_index;
                        rhi::command_context& commands = bind_compute( context, pipeline, constants, { context.uav( d.color_out ) } );
                        commands.set_constant_buffer( bound );
                        dispatch_pixels( commands, constants.width, constants.height, shader::lighting_group_size );
                    } );
                blackboard.set( slots::scene_color, data.color_out );
            }

        private:
            rhi::unique_pipeline m_pipeline;
            shared_texture m_brdf_lut;   // 機能どうしで共有する BRDF の表(feature_context::brdf_lut())
        };
    }

    static feature_result create_lighting( const feature_context& context )
    {
        auto pipeline = context.create_compute_pipeline( "ne.lighting.cs" );
        if( !pipeline )
        {
            return pipeline.error();
        }
        auto brdf_lut = context.brdf_lut();
        if( !brdf_lut )
        {
            return brdf_lut.error();
        }
        return std::make_unique<lighting_feature>( std::move( pipeline ).value(), std::move( brdf_lut ).value() );
    }
}

namespace ne::render
{
    const feature_type builtin::lighting{ "ne.lighting", &features::create_lighting, { render_phase::lighting } };
}
