// ne.taa(after_lighting): 時間方向のアンチエイリアス(TAA)。
// - prepare_view() で、カメラに Halton(2, 3) の列でサブピクセルのジッターを入れる(jitter_phases フレームで1周)
// - build() で、HDR の scene_color を前のフレームの結果(履歴)と混ぜる(taa.hlsl)。履歴はレンダーグラフの
//   history_texture()(2 枚を交互に使う)で、書いた方をそのまま scene_color にする(次のフレームはそれを履歴として読む)
// - 最初のフレーム、出力の大きさ・形式が変わったとき、renderer::reset_history() の後は、履歴を使わない(valid が false)
// - render::still_view のビュー(1 枚だけ描く)では、ジッターも混ぜることもしない
// 読むスロット: scene_color、scene_depth、motion_vectors(任意。無ければカメラの動きだけで戻す)
// 書くスロット: scene_color(履歴のテクスチャ)

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/common.h"

#include "ne/core/math.h"
#include "ne/render/slots.h"

#include "interop/taa.h"

namespace ne::render::features
{
    namespace
    {
        constexpr u32 max_jitter_phases = 128;

        class taa_feature final : public render_feature
        {
        public:
            explicit taa_feature( rhi::unique_pipeline pipeline ) : m_pipeline( std::move( pipeline ) ) {}

            void parameters( parameter_list& list ) override
            {
                list.add( "jitter_phases", m_jitter_phases, 1u, max_jitter_phases );
                list.add( "blend", m_blend, 0.01f, 1.0f );
                list.add( "variance_gamma", m_variance_gamma, 0.25f, 4.0f );
                list.add( "catmull_rom", m_catmull_rom );
            }

            void prepare_view( render_view& view ) override
            {
                if( view.parameters.find<still_view>() != nullptr )
                {
                    return;   // 1 枚だけ描く(ジッターも履歴も使わない)
                }
                view.temporal_accumulation = true;
                if( m_jitter_phases <= 1 || view.width == 0 || view.height == 0 )
                {
                    return;
                }
                const u32 index = static_cast<u32>( view.frame_index % m_jitter_phases ) + 1;   // Halton 列は 1 から
                const glm::vec2 offset( math::halton( index, 2 ) - 0.5f, math::halton( index, 3 ) - 0.5f );
                view.camera.set_jitter( offset, view.width, view.height );
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const rg_texture color = blackboard.get( slots::scene_color );
                const rg_texture depth = blackboard.get( slots::scene_depth );
                const rg_texture motion = blackboard.find( slots::motion_vectors );
                if( !color || !depth || view.parameters.find<still_view>() != nullptr )
                {
                    return;
                }
                rg_texture_desc desc = graph.desc( color );
                desc.clear_color = {};   // 履歴は UAV で書くので、最適化されたクリアの値は要らない
                const rg_texture_history history = graph.history_texture( "history", desc );
                if( !history.current )
                {
                    return;   // 作れなかった(グラフのエラーに入っている)
                }

                const shader::taa_constants constants = {
                    .color = shader::invalid_index,   // 以下はパスの中で設定する
                    .depth = shader::invalid_index,
                    .motion = shader::invalid_index,
                    .history = shader::invalid_index,
                    .width = desc.width,
                    .height = desc.height,
                    .history_valid = history.valid ? 1u : 0u,
                    .catmull_rom = m_catmull_rom ? 1u : 0u,
                    .blend = m_blend,
                    .variance_gamma = m_variance_gamma,
                };

                struct pass_data
                {
                    rg_texture color;
                    rg_texture depth;
                    rg_texture motion;
                    rg_texture history;
                    rg_texture output;
                };
                graph.add_pass<pass_data>(
                    "taa", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        d.color = builder.read( color );
                        d.depth = builder.read( depth );
                        d.motion = motion ? builder.read( motion ) : rg_texture{};
                        d.history = builder.read( history.previous );
                        d.output = builder.write( history.current );
                    },
                    [ pipeline = m_pipeline.get(), constants ]( const pass_data& d, rg_context& context ) {
                        shader::taa_constants c = constants;
                        c.color = context.bindless( d.color );
                        c.depth = context.bindless( d.depth );
                        c.motion = d.motion ? context.bindless( d.motion ) : shader::invalid_index;
                        c.history = context.bindless( d.history );
                        rhi::command_context& commands = bind_compute( context, pipeline, c, { context.uav( d.output ) } );
                        dispatch_pixels( commands, c.width, c.height, shader::taa_group_size );
                    } );
                blackboard.set( slots::scene_color, history.current );
            }

        private:
            rhi::unique_pipeline m_pipeline;
            u32 m_jitter_phases = 8;
            float m_blend = 0.08f;
            float m_variance_gamma = 1.0f;
            bool m_catmull_rom = true;
        };
    }

    static feature_result create_taa( const feature_context& context )
    {
        auto pipeline = context.create_compute_pipeline( "ne.taa.cs" );
        if( !pipeline )
        {
            return pipeline.error();
        }
        return std::make_unique<taa_feature>( std::move( pipeline ).value() );
    }
}

namespace ne::render
{
    const feature_type builtin::taa{ "ne.taa", &features::create_taa, { render_phase::after_lighting } };
}
