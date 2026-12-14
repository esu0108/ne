// ne.exposure(post_process): 露出(自動・手動)を compute キューで求める。ブルームと並んで動く。
// 読むスロット: scene_color(自動のとき)
// 書くスロット: exposure(shader::exposure_state)
//
// 自動露出は、輝度の対数のヒストグラムの暗い側と明るい側を除いた平均を目標にし、時間をかけて近づける(明暗への順応)。
// 露出の状態はフレームをまたいで持つ(レンダーグラフの persistent_buffer())。初めてのフレームと
// renderer::reset_history() の後は、順応せずに目標の値にする。

#include "ne/render/builtin_features.h"
#include "render/features/builtin.h"
#include "render/features/common.h"

#include "ne/render/slots.h"

#include "ne/interop/exposure_state.h"

#include "interop/exposure.h"

#include <algorithm>

namespace ne::render::features
{
    namespace
    {
        enum class exposure_mode : u32
        {
            automatic = shader::exposure_automatic,   // ヒストグラムから決める
            manual = shader::exposure_manual,         // ev100 を使う
        };
        constexpr std::string_view exposure_mode_names[] = { "automatic", "manual" };

        // EV100 は ISO 100 での露出値(大きいほど暗く写る)
        struct exposure_settings
        {
            exposure_mode mode = exposure_mode::automatic;
            float ev100 = 0.0f;   // 手動のときの EV100
            // 自動露出の補正(EV。正で暗く、負で明るく)。反射光式の露出計(K = 12.5)は平均を 18% の灰色より暗くコピーするので、
            // 既定で 1 段明るくする
            float compensation = -1.0f;
            float min_ev100 = -6.0f;          // 自動露出の範囲
            float max_ev100 = 16.0f;
            float speed_up = 3.0f;            // 明るくなるとき(EV が上がるとき)の順応の速さ(1/秒)
            float speed_down = 1.0f;          // 暗くなるとき
            float low_percentile = 0.5f;      // これより暗いピクセルは平均に入れない
            float high_percentile = 0.95f;    // これより明るいピクセルは平均に入れない
        };

        static_assert( shader::exposure_histogram_tile * shader::exposure_histogram_tile == shader::exposure_bins );
        constexpr rg_buffer_desc histogram_desc = { shader::exposure_bins * sizeof( u32 ) };

        struct exposure_pipelines
        {
            rhi::unique_pipeline clear;
            rhi::unique_pipeline histogram;
            rhi::unique_pipeline adapt;
        };

        class exposure_feature final : public render_feature
        {
        public:
            explicit exposure_feature( exposure_pipelines pipelines ) : m_pipelines( std::move( pipelines ) ) {}

            void parameters( parameter_list& list ) override
            {
                list.add( "mode", m_settings.mode, exposure_mode_names );
                list.add( "ev100", m_settings.ev100, -10.0f, 24.0f );
                list.add( "compensation", m_settings.compensation, -10.0f, 10.0f );
                list.add( "min_ev100", m_settings.min_ev100, -10.0f, 24.0f );
                list.add( "max_ev100", m_settings.max_ev100, -10.0f, 24.0f );
                list.add( "speed_up", m_settings.speed_up, 0.01f, 100.0f );
                list.add( "speed_down", m_settings.speed_down, 0.01f, 100.0f );
                list.add( "low_percentile", m_settings.low_percentile, 0.0f, 1.0f );
                list.add( "high_percentile", m_settings.high_percentile, 0.0f, 1.0f );
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const rg_texture color = blackboard.get( slots::scene_color );
                if( !color )
                {
                    return;
                }
                const rg_persistent_buffer state = graph.persistent_buffer( "state", { sizeof( shader::exposure_state ) } );
                if( !state.buffer )
                {
                    return;   // 作れなかった(グラフのエラーに入っている)
                }
                const shader::exposure_constants constants = make_constants( graph.desc( color ), view, state.valid );
                const bool automatic = m_settings.mode == exposure_mode::automatic;

                struct histogram_data
                {
                    rg_buffer histogram;
                    rg_texture color;
                };
                rg_buffer histogram;
                if( automatic )
                {
                    const histogram_data& clear = graph.add_pass<histogram_data>(
                        "exposure.clear", queue_type::async_compute,
                        [ & ]( rg_builder& builder, histogram_data& d ) {
                            d.histogram = builder.write( builder.create_buffer( "exposure.histogram", histogram_desc ) );
                        },
                        [ pipeline = m_pipelines.clear.get(), constants ]( const histogram_data& d, rg_context& context ) {
                            bind_compute( context, pipeline, constants, { context.uav( d.histogram ) } ).dispatch( 1 );
                        } );
                    const histogram_data& count = graph.add_pass<histogram_data>(
                        "exposure.histogram", queue_type::async_compute,
                        [ & ]( rg_builder& builder, histogram_data& d ) {
                            d.color = builder.read( color );
                            d.histogram = builder.write( clear.histogram );
                        },
                        [ pipeline = m_pipelines.histogram.get(), constants ]( const histogram_data& d, rg_context& context ) {
                            shader::exposure_constants c = constants;
                            c.color = context.bindless( d.color );
                            dispatch_pixels( bind_compute( context, pipeline, c, { context.uav( d.histogram ) } ), c.width, c.height, shader::exposure_histogram_tile );
                        } );
                    histogram = count.histogram;
                }

                struct adapt_data
                {
                    rg_buffer histogram;
                    rg_buffer state;
                };
                const adapt_data& adapt = graph.add_pass<adapt_data>(
                    "exposure.adapt", queue_type::async_compute,
                    [ & ]( rg_builder& builder, adapt_data& d ) {
                        // 手動のときヒストグラムは読まない(空のまま UAV に置くだけ)
                        d.histogram = builder.write( histogram ? histogram : builder.create_buffer( "exposure.histogram", histogram_desc ) );
                        d.state = builder.write( state.buffer );
                    },
                    [ pipeline = m_pipelines.adapt.get(), constants ]( const adapt_data& d, rg_context& context ) {
                        bind_compute( context, pipeline, constants, { context.uav( d.histogram ), context.uav( d.state ) } ).dispatch( 1 );
                    } );
                blackboard.set( slots::exposure, adapt.state );
            }

        private:
            shader::exposure_constants make_constants( const rg_texture_desc& color, const render_view& view, bool has_state ) const
            {
                return {
                    .color = shader::invalid_index,   // histogram のパスで設定する
                    .width = color.width,
                    .height = color.height,
                    .mode = static_cast<shader::uint>( m_settings.mode ),
                    .manual_ev100 = m_settings.ev100,
                    .compensation = m_settings.compensation,
                    .delta_time = std::clamp( view.delta_time, 0.0f, 0.25f ),   // 止まっていた後に飛ばない
                    .speed_up = m_settings.speed_up,
                    .speed_down = m_settings.speed_down,
                    .min_ev100 = m_settings.min_ev100,
                    .max_ev100 = m_settings.max_ev100,
                    .low_percent = m_settings.low_percentile,
                    .high_percent = m_settings.high_percentile,
                    .reset = has_state ? 0u : 1u,
                };
            }

            exposure_pipelines m_pipelines;
            exposure_settings m_settings;
        };
    }

    static feature_result create_exposure( const feature_context& context )
    {
        auto pipelines = create_compute_pipelines( context, "ne.exposure_clear.cs", "ne.exposure_histogram.cs", "ne.exposure_adapt.cs" );
        if( !pipelines )
        {
            return pipelines.error();
        }
        auto& [ clear, histogram, adapt ] = *pipelines;
        return std::make_unique<exposure_feature>( exposure_pipelines{ std::move( clear ), std::move( histogram ), std::move( adapt ) } );
    }
}

namespace ne::render
{
    const feature_type builtin::exposure{ "ne.exposure", &features::create_exposure, { render_phase::post_process } };
}
