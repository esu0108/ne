// ne.output(output): scene_color(表示用の線形な値)を final_output へ書く(出力変換)。
// バックバッファが sRGB の形式でなければ、シェーダーで sRGB に符号化する。
// HDR10 のときは何もしない(UI と合わせてから符号化するので、compose のフェーズの ne.compose が書く)。
// 読むスロット: scene_color、final_output

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/common.h"

#include "ne/render/slots.h"

#include "interop/output.h"

#include <utility>

namespace ne::render::features
{
    namespace
    {
        class output_feature final : public render_feature
        {
        public:
            output_feature( rhi::device& device, graphics_shaders shaders )
                : m_pipelines( device, std::move( shaders ), { .cull = rhi::cull_mode::none, .debug_name = "ne.output" } )
            {
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                if( view.parameters.get<output_settings>().mode == output_mode::hdr10 )
                {
                    return;
                }
                const rg_texture source = blackboard.get( slots::scene_color );
                const rg_texture target = blackboard.get( slots::final_output );
                if( !source || !target )
                {
                    return;   // エラーはブラックボードが記録している
                }
                const rhi::format format = graph.desc( target ).format;
                const rhi::pipeline_handle pipeline = m_pipelines.get( graph, format );
                if( !pipeline )
                {
                    return;
                }
                const bool encode_srgb = format != rhi::format::r8g8b8a8_unorm_srgb && format != rhi::format::b8g8r8a8_unorm_srgb;

                struct pass_data
                {
                    rg_texture source;
                };
                graph.add_pass<pass_data>(
                    "output", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        d.source = builder.read( source );
                        builder.color_target( target, rhi::load_op::discard );   // 全画面を上書きする
                    },
                    [ pipeline, encode_srgb ]( const pass_data& d, rg_context& context ) {
                        rhi::command_context& commands = context.commands();
                        commands.set_pipeline( pipeline );
                        commands.set_constants( shader::output_constants{ .source = context.bindless( d.source ), .encode_srgb = encode_srgb ? 1u : 0u } );
                        commands.draw( 3 );
                    } );
            }

        private:
            format_pipelines m_pipelines;
        };
    }

    static feature_result create_output( const feature_context& context )
    {
        auto shaders = context.load_graphics_shaders( "ne.output.vs", "ne.output.ps" );
        if( !shaders )
        {
            return shaders.error();
        }
        return std::make_unique<output_feature>( context.device, std::move( shaders ).value() );
    }
}

namespace ne::render
{
    const feature_type builtin::output{ "ne.output", &features::create_output, { render_phase::output } };
}
