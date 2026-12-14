// ne.bloom(post_process): ブルーム(Call of Duty: Advanced Warfare の方式。閾値を使わず、エネルギーを保つ)。
// scene_color の半分の大きさから縮小を重ね、小さい段から拡大して足していく。
// 読むスロット: scene_color
// 書くスロット: bloom(scene_color の半分の解像度、露出をかける前の線形 HDR)。トーンマッピングが scene_color と混ぜる

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/common.h"

#include "ne/render/slots.h"

#include "interop/bloom.h"

#include <array>

namespace ne::render::features
{
    namespace
    {
        constexpr u32 max_bloom_levels = 6;
        constexpr rhi::format level_format = rhi::format::r11g11b10_float;

        // 段の大きさ(scene_color の半分から、2 ピクセルを下回るまで最大 max_levels 段)
        struct bloom_levels
        {
            std::array<rg_texture_desc, max_bloom_levels> descs = {};
            u32 count = 0;

            static bloom_levels of( const rg_texture_desc& color, u32 max_levels )
            {
                bloom_levels levels;
                for( u32 w = color.width / 2, h = color.height / 2; levels.count < max_levels && w >= 2 && h >= 2; w /= 2, h /= 2 )
                {
                    levels.descs[ levels.count++ ] = { .width = w, .height = h, .format = level_format };
                }
                return levels;
            }
        };

        struct pass_data
        {
            rg_texture source;
            rg_texture addend;
            rg_texture out;
        };

        void dispatch( rg_context& context, rhi::pipeline_handle pipeline, rg_texture out, const shader::bloom_constants& constants )
        {
            dispatch_pixels( bind_compute( context, pipeline, constants, { context.uav( out ) } ), constants.width, constants.height,
                             shader::bloom_group_size );
        }

        class bloom_feature final : public render_feature
        {
        public:
            bloom_feature( rhi::unique_pipeline downsample, rhi::unique_pipeline upsample )
                : m_downsample( std::move( downsample ) ), m_upsample( std::move( upsample ) )
            {
            }

            void parameters( parameter_list& list ) override { list.add( "levels", m_levels, 1u, max_bloom_levels ); }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& ) override
            {
                const rg_texture color = blackboard.get( slots::scene_color );
                if( !color )
                {
                    return;
                }
                const bloom_levels levels = bloom_levels::of( graph.desc( color ), m_levels );
                if( levels.count == 0 )
                {
                    return;
                }
                const std::array<rg_texture, max_bloom_levels> down = add_downsamples( graph, color, levels );
                blackboard.set( slots::bloom, add_upsamples( graph, down, levels ) );
            }

        private:
            // scene_color から段ごとに縮小する。最初の段だけ Karis 平均でホタルを抑える
            std::array<rg_texture, max_bloom_levels> add_downsamples( render_graph& graph, rg_texture color, const bloom_levels& levels ) const
            {
                std::array<rg_texture, max_bloom_levels> down = {};
                rg_texture source = color;
                for( u32 i = 0; i < levels.count; ++i )
                {
                    const pass_data& data = graph.add_pass<pass_data>(
                        graph.numbered_name( "bloom.down", i ), queue_type::graphics,
                        [ & ]( rg_builder& builder, pass_data& d ) {
                            d.source = builder.read( source );
                            d.out = builder.write( builder.create_texture( graph.numbered_name( "bloom.down", i ), levels.descs[ i ] ) );
                        },
                        [ pipeline = m_downsample.get(), karis = i == 0 ]( const pass_data& d, rg_context& context ) {
                            const rg_texture_desc& size = context.desc( d.out );
                            dispatch( context, pipeline, d.out,
                                      { .source = context.bindless( d.source ),
                                        .addend = shader::invalid_index,
                                        .width = size.width,
                                        .height = size.height,
                                        .karis = karis ? 1u : 0u,
                                        .radius = 0.0f,
                                        .scale = 1.0f } );
                        } );
                    down[ i ] = data.out;
                    source = data.out;
                }
                return down;
            }

            // 小さい段から拡大して、同じ大きさの縮小の段と足す。最後(いちばん大きい段)で段数の平均にする
            rg_texture add_upsamples( render_graph& graph, const std::array<rg_texture, max_bloom_levels>& down, const bloom_levels& levels ) const
            {
                rg_texture up = down[ levels.count - 1 ];
                for( u32 i = levels.count - 1; i-- > 0; )
                {
                    const float scale = i == 0 ? 1.0f / static_cast<float>( levels.count ) : 1.0f;
                    const pass_data& data = graph.add_pass<pass_data>(
                        graph.numbered_name( "bloom.up", i ), queue_type::graphics,
                        [ & ]( rg_builder& builder, pass_data& d ) {
                            d.source = builder.read( up );
                            d.addend = builder.read( down[ i ] );
                            d.out = builder.write(
                                builder.create_texture( i == 0 ? std::string_view( "bloom" ) : graph.numbered_name( "bloom.up", i ), levels.descs[ i ] ) );
                        },
                        [ pipeline = m_upsample.get(), scale ]( const pass_data& d, rg_context& context ) {
                            const rg_texture_desc& size = context.desc( d.out );
                            dispatch( context, pipeline, d.out,
                                      { .source = context.bindless( d.source ),
                                        .addend = context.bindless( d.addend ),
                                        .width = size.width,
                                        .height = size.height,
                                        .karis = 0,
                                        .radius = 1.0f,
                                        .scale = scale } );
                        } );
                    up = data.out;
                }
                return up;
            }

            rhi::unique_pipeline m_downsample;
            rhi::unique_pipeline m_upsample;
            u32 m_levels = max_bloom_levels;
        };
    }

    static feature_result create_bloom( const feature_context& context )
    {
        auto pipelines = create_compute_pipelines( context, "ne.bloom_downsample.cs", "ne.bloom_upsample.cs" );
        if( !pipelines )
        {
            return pipelines.error();
        }
        auto& [ downsample, upsample ] = *pipelines;
        return std::make_unique<bloom_feature>( std::move( downsample ), std::move( upsample ) );
    }
}

namespace ne::render
{
    const feature_type builtin::bloom{ "ne.bloom", &features::create_bloom, { render_phase::post_process } };
}
