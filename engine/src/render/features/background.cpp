// ne.background(opaque): scene_color を背景色(render_view::background)で作るだけ。シーンを描かないパイプライン
// (UI だけのツール。app::ui_pipeline)の土台。シーンを描くなら ne.gbuffer が同じことをするので要らない。
// 書くスロット: scene_color

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"

#include "ne/render/slots.h"

namespace ne::render::features
{
    namespace
    {
        constexpr rhi::format scene_color_format = rhi::format::r16g16b16a16_float;   // ne.gbuffer と同じ

        class background_feature final : public render_feature
        {
        public:
            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                struct pass_data
                {
                    rg_texture color;
                };
                const pass_data& data = graph.add_pass<pass_data>(
                    "background", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        d.color = builder.create_texture(
                            "scene_color", { .width = view.width, .height = view.height, .format = scene_color_format, .clear_color = view.background } );
                        builder.color_target( d.color, rhi::load_op::clear, view.background );   // 塗るのはクリアだけ
                    },
                    []( const pass_data&, rg_context& ) {} );
                blackboard.set( slots::scene_color, data.color );
            }
        };
    }

    static feature_result create_background( const feature_context& )
    {
        return std::make_unique<background_feature>();
    }
}

namespace ne::render
{
    const feature_type builtin::background{ "ne.background", &features::create_background, { render_phase::opaque } };
}
