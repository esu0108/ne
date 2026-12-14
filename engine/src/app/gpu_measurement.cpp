#include "gpu_measurement.h"

#include "ne/rhi/device.h"

#include <algorithm>
#include <utility>

namespace ne::app
{
    gpu_measurement::gpu_measurement( const gpu_measurement_desc& desc ) : m_desc( desc )
    {
        m_desc.samples = std::max( m_desc.samples, 1u );
    }

    void gpu_measurement::start( const pipeline_request& request, rhi::swap_chain& swap )
    {
        if( !m_request && m_desc.without_vsync )
        {
            m_swap = &swap;
            m_vsync_before = swap.vsync();
            swap.set_vsync( false );
        }
        m_request = request;
        m_drawn = 0;
        m_skipped = 0;
        m_samples.clear();
    }

    std::optional<gpu_measurement::result> gpu_measurement::drawn( std::span<const render::rg_pass_timing> timings )
    {
        if( !m_request )
        {
            return std::nullopt;
        }
        ++m_drawn;
        m_skipped = 0;
        if( m_drawn < rhi::frames_in_flight + 2 + m_desc.warmup )
        {
            return std::nullopt;   // まだ測り始めたフレームの時間が読み戻せていない・捨てるフレーム
        }
        m_samples.emplace_back( timings.begin(), timings.end() );
        if( m_samples.size() < m_desc.samples )
        {
            return std::nullopt;
        }
        result out{ .request = *m_request, .timings = std::move( m_samples[ render::median_frame( m_samples ) ] ) };
        finish();
        return out;
    }

    std::optional<pipeline_request> gpu_measurement::skipped()
    {
        if( !m_request || ++m_skipped < m_desc.max_skipped )
        {
            return std::nullopt;
        }
        const pipeline_request request = *m_request;
        finish();
        return request;
    }

    void gpu_measurement::cancel()
    {
        finish();
    }

    void gpu_measurement::finish()
    {
        m_request.reset();
        m_drawn = 0;
        m_skipped = 0;
        m_samples.clear();
        if( m_swap && m_vsync_before )
        {
            m_swap->set_vsync( *m_vsync_before );
        }
        m_swap = nullptr;
        m_vsync_before.reset();
    }
}
