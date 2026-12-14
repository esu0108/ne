// ne.material_preview(lighting): マテリアルの確認の球を描く(エディタのマテリアルのタブ。ne/render/material_preview.h、material_preview.hlsl)。
// 常駐描画シーンは描かない。view.parameters の material_preview が無ければ背景だけ。
// - 光: material_preview の平行光源(影なし)・環境光(IBL か render_view::light の半球の色)・自己発光。光の値の準備は lighting_common.h
// 書くスロット: scene_color(背景色でクリア)、scene_depth(ne.environment_background が背景の所を見分ける)

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/lighting_common.h"

#include "ne/render/material_preview.h"
#include "ne/render/slots.h"

#include "interop/material_preview.h"

#include <optional>
#include <utility>

namespace ne::render::features
{
    namespace
    {
        constexpr rhi::format scene_color_format = rhi::format::r16g16b16a16_float;   // ne.forward と同じ
        constexpr rhi::format depth_format = rhi::format::d32_float;
        constexpr u32 sphere_vertices = shader::material_preview_rings * shader::material_preview_segments * 6;

        shader::material_preview_frame make_frame( const render_view& view, const material_preview& preview, u32 brdf_lut )
        {
            shader::material_preview_frame frame = {};
            frame.flags = preview.group_flags;
            frame.light_direction = glm::normalize( preview.light_direction );
            frame.light_illuminance = preview.light_illuminance;
            frame.environment = make_environment_light( view, brdf_lut );
            frame.surface = preview.material;
            return frame;
        }

        class material_preview_feature final : public render_feature
        {
        public:
            material_preview_feature( rhi::unique_pipeline pipeline, shared_texture brdf_lut )
                : m_pipeline( std::move( pipeline ) ), m_brdf_lut( std::move( brdf_lut ) )
            {
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                struct pass_data
                {
                    rg_texture color;
                    rg_texture depth;
                };
                const material_preview* preview = view.parameters.find<material_preview>();
                std::optional<shader::material_preview_frame> frame;
                if( preview )
                {
                    frame = make_frame( view, *preview, m_brdf_lut.bindless );
                }
                const pass_data& data = graph.add_pass<pass_data>(
                    "material_preview", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        d.color = builder.create_texture(
                            "scene_color", { .width = view.width, .height = view.height, .format = scene_color_format, .clear_color = view.background } );
                        d.depth = builder.create_texture( "scene_depth", { .width = view.width, .height = view.height, .format = depth_format } );
                        builder.color_target( d.color, rhi::load_op::clear, view.background );
                        builder.depth_target( d.depth, { .load = rhi::load_op::clear } );
                    },
                    [ pipeline = m_pipeline.get(), frame ]( const pass_data&, rg_context& context ) {
                        if( !frame )
                        {
                            return;
                        }
                        rhi::command_context& commands = context.commands();
                        commands.set_pipeline( pipeline );
                        commands.set_constant_buffer( *frame );
                        commands.draw( sphere_vertices );
                    } );
                blackboard.set( slots::scene_color, data.color );
                blackboard.set( slots::scene_depth, data.depth );
            }

        private:
            rhi::unique_pipeline m_pipeline;
            shared_texture m_brdf_lut;   // 機能どうしで共有する BRDF の表(feature_context::brdf_lut())
        };
    }

    static feature_result create_material_preview( const feature_context& context )
    {
        auto shaders = context.load_graphics_shaders( "ne.material_preview.vs", "ne.material_preview.ps" );
        if( !shaders )
        {
            return shaders.error();
        }
        // 裏面はシェーダーが見分けて捨てる(両面のマテリアルは内側も描く)
        auto pipeline = shaders->create_pipeline( context.device, { .render_target_formats = { scene_color_format },
                                                                     .depth_format = depth_format,
                                                                     .cull = rhi::cull_mode::none,
                                                                     .depth_test = true,
                                                                     .depth_write = true,
                                                                     .debug_name = "ne.material_preview" } );
        if( !pipeline )
        {
            return pipeline.error();
        }
        auto brdf_lut = context.brdf_lut();
        if( !brdf_lut )
        {
            return brdf_lut.error();
        }
        return std::make_unique<material_preview_feature>( std::move( pipeline ).value(), std::move( brdf_lut ).value() );
    }
}

namespace ne::render
{
    const feature_type builtin::material_preview{ "ne.material_preview", &features::create_material_preview, { render_phase::lighting } };
}
