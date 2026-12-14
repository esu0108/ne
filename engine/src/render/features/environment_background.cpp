// ne.environment_background(after_lighting): 何も描かれていない所に、背景の環境(environment_lighting::background。空なら環境光の環境)を
// 描く(mip 0 を視線の向きで、強さと回転を掛けて)。環境が無い・読み込み中なら何もしない(背景は view.background のまま)。
// compute で新しい scene_color に書く(入力を読むだけなので、ne.taa の履歴のようなフレームをまたぐテクスチャの後に置いても書ける)。
// 空と大気(ne.atmosphere)を後に置けば、空が背景を描き直す。environment_background.hlsl
// 読むスロット: scene_color、scene_depth
// 書くスロット: scene_color(新しいテクスチャ)

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/common.h"

#include "ne/render/environment.h"
#include "ne/render/slots.h"

#include "interop/environment_background.h"

#include <cmath>
#include <optional>
#include <utility>

namespace ne::render::features
{
    namespace
    {
        class environment_background_feature final : public render_feature
        {
        public:
            explicit environment_background_feature( rhi::unique_pipeline pipeline ) : m_pipeline( std::move( pipeline ) ) {}

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const environment_lighting* lighting = view.parameters.find<environment_lighting>();
                const std::optional<environment_background> background = lighting ? background_of( *lighting ) : std::nullopt;
                if( !background )
                {
                    return;
                }
                const rg_texture color = blackboard.get( slots::scene_color );
                const rg_texture depth = blackboard.get( slots::scene_depth );
                if( !color || !depth )
                {
                    return;
                }
                const shader::environment_background_frame frame = {
                    .rotation = glm::vec2( std::cos( background->rotation ), std::sin( background->rotation ) ),
                    .intensity = background->intensity,
                    .cube = background->environment->cube_bindless,
                };

                struct pass_data
                {
                    rg_texture color, depth, output;
                };
                rg_texture_desc desc = graph.desc( color );
                desc.clear_color = {};   // UAV で書く
                const pass_data& pass = graph.add_pass<pass_data>(
                    "environment_background", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        d.color = builder.read( color );
                        d.depth = builder.read( depth );
                        d.output = builder.write( builder.create_texture( "scene_color.background", desc ) );
                    },
                    [ pipeline = m_pipeline.get(), frame, width = desc.width, height = desc.height ]( const pass_data& d, rg_context& context ) {
                        const shader::environment_background_constants constants = {
                            .color = context.bindless( d.color ), .depth = context.bindless( d.depth ), .width = width, .height = height };
                        rhi::command_context& commands = bind_compute( context, pipeline, constants, { context.uav( d.output ) } );
                        commands.set_constant_buffer( frame );
                        dispatch_pixels( commands, width, height, shader::environment_background_group_size );
                    } );
                blackboard.set( slots::scene_color, pass.output );
            }

        private:
            rhi::unique_pipeline m_pipeline;
        };
    }

    static feature_result create_environment_background( const feature_context& context )
    {
        auto pipeline = context.create_compute_pipeline( "ne.environment_background.cs" );
        if( !pipeline )
        {
            return pipeline.error();
        }
        return std::make_unique<environment_background_feature>( std::move( pipeline ).value() );
    }
}

namespace ne::render
{
    const feature_type builtin::environment_background{ "ne.environment_background", &features::create_environment_background,
                                                        { render_phase::after_lighting } };
}
