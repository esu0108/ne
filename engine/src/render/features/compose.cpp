// ne.compose(compose): HDR10 のとき、scene_color(トーンマッピングの後)と ui_overlay(ne.ui)を合わせて
// Rec.2020 の PQ に符号化し、final_output へ書く(compose.hlsl)。SDR のときは何もしない(ne.output と ne.ui が書く)。
// 読むスロット: scene_color(任意。無ければ黒)、ui_overlay(任意)、final_output

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/common.h"

#include "ne/render/slots.h"

#include "interop/compose.h"

#include <algorithm>
#include <utility>

namespace ne::render::features
{
    namespace
    {
        class compose_feature final : public render_feature
        {
        public:
            compose_feature( rhi::device& device, graphics_shaders shaders )
                : m_pipelines( device, std::move( shaders ), { .cull = rhi::cull_mode::none, .debug_name = "ne.compose" } )
            {
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const output_settings output = view.parameters.get<output_settings>();
                if( output.mode != output_mode::hdr10 )
                {
                    return;
                }
                const rg_texture target = blackboard.get( slots::final_output );
                if( !target )
                {
                    return;
                }
                const rg_texture scene_color = blackboard.find( slots::scene_color );
                const rg_texture overlay = blackboard.find( slots::ui_overlay );
                const rg_texture_desc target_desc = graph.desc( target );
                const rhi::pipeline_handle pipeline = m_pipelines.get( graph, target_desc.format );
                if( !pipeline )
                {
                    return;
                }

                const float paper_white = std::max( output.paper_white, 1.0f );
                const shader::compose_constants base = {
                    .scene = shader::invalid_index,
                    .overlay = shader::invalid_index,
                    .paper_white = paper_white,
                    .ui_white = std::max( output.ui_white, 1.0f ),
                    .peak = std::max( output.peak, paper_white ),
                    .width = static_cast<float>( target_desc.width ),
                    .height = static_cast<float>( target_desc.height ),
                };
                struct pass_data
                {
                    rg_texture scene;
                    rg_texture overlay;
                };
                graph.add_pass<pass_data>(
                    "compose", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        if( scene_color )
                        {
                            d.scene = builder.read( scene_color );
                        }
                        if( overlay )
                        {
                            d.overlay = builder.read( overlay );
                        }
                        builder.color_target( target, rhi::load_op::discard );   // 全画面を上書きする
                    },
                    [ pipeline, base ]( const pass_data& d, rg_context& context ) {
                        shader::compose_constants constants = base;
                        if( d.scene )
                        {
                            constants.scene = context.bindless( d.scene );
                        }
                        if( d.overlay )
                        {
                            constants.overlay = context.bindless( d.overlay );
                        }
                        rhi::command_context& commands = context.commands();
                        commands.set_pipeline( pipeline );
                        commands.set_constants( constants );
                        commands.draw( 3 );
                    } );
            }

        private:
            format_pipelines m_pipelines;
        };
    }

    static feature_result create_compose( const feature_context& context )
    {
        auto shaders = context.load_graphics_shaders( "ne.output.vs", "ne.compose.ps" );
        if( !shaders )
        {
            return shaders.error();
        }
        return std::make_unique<compose_feature>( context.device, std::move( shaders ).value() );
    }
}

namespace ne::render
{
    const feature_type builtin::compose{ "ne.compose", &features::create_compose, { render_phase::compose } };
}
