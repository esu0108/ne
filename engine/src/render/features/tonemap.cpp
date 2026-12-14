// ne.tonemap(output、ne.output の前): scene_color にブルームを混ぜ、露出を掛けてトーンマッピングし、
// 表示用の線形な値(0〜1、Rec.709 の原色)を新しいテクスチャに書く。
// 読むスロット: scene_color、bloom(任意)、exposure(任意。無ければ倍率 1)
// 書くスロット: scene_color
//
// mode: agx(既定。明るい部分で色相がずれにくい)/ neutral(Khronos PBR Neutral)/ none(0〜1 に切るだけ)

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/common.h"

#include "ne/render/slots.h"

#include "interop/tonemap.h"

#include <algorithm>

namespace ne::render::features
{
    namespace
    {
        enum class tonemap_mode : u32
        {
            agx = shader::tonemap_agx,
            neutral = shader::tonemap_neutral,
            none = shader::tonemap_none,
        };
        constexpr std::string_view tonemap_mode_names[] = { "agx", "neutral", "none" };

        class tonemap_feature final : public render_feature
        {
        public:
            explicit tonemap_feature( rhi::unique_pipeline pipeline ) : m_pipeline( std::move( pipeline ) ) {}

            void parameters( parameter_list& list ) override
            {
                list.add( "mode", m_mode, tonemap_mode_names );
                list.add( "bloom_strength", m_bloom_strength, 0.0f, 1.0f );
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const rg_texture color = blackboard.get( slots::scene_color );
                if( !color )
                {
                    return;
                }
                const rg_texture bloom = blackboard.find( slots::bloom );
                const rg_buffer exposure = blackboard.find( slots::exposure );
                const rg_texture_desc desc = graph.desc( color );
                // HDR10: 1 = 紙の白で、モニターの最大まで伸ばす。AgX の近似は 0〜1 の表示向けなので、PBR Neutral の伸ばした形を使う
                const output_settings output = view.parameters.get<output_settings>();
                const bool hdr = output.mode == output_mode::hdr10;
                const float peak = hdr ? std::max( output.peak / std::max( output.paper_white, 1.0f ), 1.0f ) : 1.0f;
                const tonemap_mode mode = hdr && m_mode == tonemap_mode::agx ? tonemap_mode::neutral : m_mode;

                struct pass_data
                {
                    rg_texture color;
                    rg_texture bloom;
                    rg_buffer exposure;
                    rg_texture out;
                };
                const pass_data& data = graph.add_pass<pass_data>(
                    "tonemap", queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& d ) {
                        d.color = builder.read( color );
                        if( bloom )
                        {
                            d.bloom = builder.read( bloom );
                        }
                        if( exposure )
                        {
                            d.exposure = builder.read( exposure );
                        }
                        d.out = builder.write( builder.create_texture(
                            "scene_color.display", { .width = desc.width, .height = desc.height, .format = desc.format } ) );
                    },
                    [ pipeline = m_pipeline.get(), mode, peak, strength = m_bloom_strength ]( const pass_data& d,
                                                                                                 rg_context& context ) {
                        const rg_texture_desc& size = context.desc( d.out );
                        const shader::tonemap_constants constants = {
                            .color = context.bindless( d.color ),
                            .bloom = d.bloom ? context.bindless( d.bloom ) : shader::invalid_index,
                            .exposure = d.exposure ? context.bindless( d.exposure ) : shader::invalid_index,
                            .width = size.width,
                            .height = size.height,
                            .op = static_cast<shader::uint>( mode ),
                            .bloom_strength = strength,
                            .peak = peak,
                        };
                        dispatch_pixels( bind_compute( context, pipeline, constants, { context.uav( d.out ) } ), size.width, size.height, shader::tonemap_group_size );
                    } );
                blackboard.set( slots::scene_color, data.out );
            }

        private:
            rhi::unique_pipeline m_pipeline;
            tonemap_mode m_mode = tonemap_mode::agx;
            float m_bloom_strength = 0.04f;
        };
    }

    static feature_result create_tonemap( const feature_context& context )
    {
        auto pipeline = context.create_compute_pipeline( "ne.tonemap.cs" );
        if( !pipeline )
        {
            return pipeline.error();
        }
        return std::make_unique<tonemap_feature>( std::move( pipeline ).value() );
    }
}

namespace ne::render
{
    const feature_type builtin::tonemap{ "ne.tonemap", &features::create_tonemap, { render_phase::output } };
}
