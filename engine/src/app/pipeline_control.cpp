#include "pipeline_control.h"

#include "ne/core/log.h"
#include "ne/render/render_pipeline.h"
#include "ne/render/renderer.h"

#include <algorithm>
#include <utility>

namespace ne::app
{
    pipeline_control::pipeline_control( runtime& rt )
        : m_runtime( rt ),
          m_gpu( { .samples = rt.measurement().samples, .warmup = rt.measurement().warmup, .without_vsync = rt.measurement().without_vsync } ),
          m_revisions( std::size_t( rt.view_pipeline_count() ) + 1, 0 )
    {
    }

    void pipeline_control::apply_rebuilds( const frame_packet& packet )
    {
        for( const pipeline_rebuild& r : packet.pipeline_rebuilds )
        {
            if( auto rebuilt = m_runtime.rebuild_pipeline( r.pipeline, r.desc ); !rebuilt )
            {
                log_warning( "パイプラインを作り直せません: {}", rebuilt.error().message );
                continue;
            }
            changed( r.pipeline );
        }
    }

    void pipeline_control::apply_parameters( const frame_packet& packet )
    {
        for( const pipeline_parameter& p : packet.pipeline_parameters )
        {
            render::render_pipeline* target = pipeline_of( p.pipeline );
            if( target == nullptr )
            {
                log_warning( "パイプライン {} はありません", p.pipeline );
                continue;
            }
            if( auto applied = target->set_parameter( p.id, p.name, p.value ); !applied )
            {
                log_warning( "{}", applied.error().message );
                continue;
            }
            changed( p.pipeline );
        }
    }

    u64 pipeline_control::revision( u32 index ) const noexcept
    {
        const std::optional<std::size_t> slot = revision_slot( index );
        return slot ? m_revisions[ *slot ] : 0;
    }

    void pipeline_control::changed( u32 index )
    {
        if( const std::optional<std::size_t> slot = revision_slot( index ) )
        {
            ++m_revisions[ *slot ];
        }
    }

    std::optional<std::size_t> pipeline_control::revision_slot( u32 index ) const noexcept
    {
        const std::size_t views = m_revisions.size() - 1;
        if( index == swap_chain_pipeline )
        {
            return views;
        }
        return index < views ? std::optional<std::size_t>( index ) : std::nullopt;
    }

    void pipeline_control::begin( const frame_packet& packet )
    {
        if( packet.pipeline_query && packet.pipeline_query->measure )
        {
            m_gpu.start( *packet.pipeline_query, m_runtime.swap_chain() );   // 前の測る頼みは置き換える
        }
    }

    // レポート: 測らない頼みはこのフレームに(描いたなら描いた後)、測る頼みは描いて GPU の時間がそろってから
    void pipeline_control::finish( const frame_packet& packet, bool drew, std::span<const u32> drawn_pipelines )
    {
        if( packet.pipeline_query && !packet.pipeline_query->measure )
        {
            publish( *packet.pipeline_query, false );
        }
        if( m_gpu.active() && drew )
        {
            measure( drawn_pipelines );
        }
    }

    std::vector<pipeline_report> pipeline_control::take_reports() { return std::exchange( m_reports, {} ); }

    render::render_pipeline* pipeline_control::pipeline_of( u32 index ) noexcept
    {
        if( index == swap_chain_pipeline )
        {
            return &m_runtime.pipeline();
        }
        return index < m_runtime.view_pipeline_count() ? &m_runtime.view_pipeline( index ) : nullptr;
    }

    const render::renderer* pipeline_control::renderer_of( u32 index )
    {
        if( pipeline_of( index ) == nullptr )
        {
            return nullptr;
        }
        return index == swap_chain_pipeline ? &m_runtime.renderer() : &m_runtime.view_renderer( index );
    }

    // レポート(機能とパラメータ・最後に描いたグラフ・パスの GPU 時間)。timings があれば、それをレポートの時間にする(測った中央値のフレーム)
    void pipeline_control::publish( const pipeline_request& request, bool measured, std::vector<render::rg_pass_timing>* timings )
    {
        render::render_pipeline* target = pipeline_of( request.pipeline );
        const render::renderer* drawn = renderer_of( request.pipeline );
        if( target == nullptr || drawn == nullptr )
        {
            return;   // パイプラインが無ければ出さない
        }
        pipeline_report report{ .pipeline = request.pipeline,
                                .features = target->describe(),
                                .types = m_runtime.features().type_infos(),
                                .graph = drawn->describe(),
                                .timings = timings ? std::move( *timings )
                                                   : std::vector<render::rg_pass_timing>( drawn->pass_timings().begin(), drawn->pass_timings().end() ) };
        report.tag = request.tag;
        report.measured = measured;
        m_reports.push_back( std::move( report ) );
    }

    // 測る頼み: 描いたビューの時間を渡し、そろったら中央値のフレームの時間でレポートを返す
    void pipeline_control::measure( std::span<const u32> drawn_pipelines )
    {
        const render::renderer* drawn = renderer_of( m_gpu.pipeline() );
        if( drawn == nullptr )
        {
            m_gpu.cancel();   // パイプラインが無くなった
            return;
        }
        // そのビューを描かなかった(パネルが隠れている): 時間は前のまま。続いたらやめて、測らずにレポートを返す
        if( m_gpu.pipeline() != swap_chain_pipeline && std::ranges::find( drawn_pipelines, m_gpu.pipeline() ) == drawn_pipelines.end() )
        {
            if( const std::optional<pipeline_request> given_up = m_gpu.skipped() )
            {
                log_warning( "GPU の時間を測れません: パイプライン {} のビューを描いていません(パネルが隠れています)", given_up->pipeline );
                publish( *given_up, false );
            }
            return;
        }
        if( std::optional<gpu_measurement::result> done = m_gpu.drawn( drawn->pass_timings() ) )
        {
            publish( done->request, true, &done->timings );
        }
    }
}
