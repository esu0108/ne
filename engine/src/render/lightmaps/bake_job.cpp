#include "render/lightmaps/bake_job.h"

#include <algorithm>

namespace ne::render::lightmaps
{
    bake_job::bake_job( const bake_job_desc& desc ) noexcept : m_desc( desc )
    {
        m_desc.samples = std::max( m_desc.samples, 1u );
        m_desc.samples_per_frame = std::max( m_desc.samples_per_frame, 1u );
        m_desc.probe_samples = std::max( m_desc.probe_samples, 1u );
        m_desc.probe_samples_per_frame = std::max( m_desc.probe_samples_per_frame, 1u );
        m_stage = first_stage();
    }

    bake_job::stage bake_job::first_stage() const noexcept
    {
        if( m_unit >= m_desc.pages + m_desc.probe_batches )
        {
            return stage::done;
        }
        return probes() ? stage::upload : stage::raster;
    }

    bake_job::step bake_job::next() const noexcept
    {
        step s{ .kind = m_stage, .page = probes() ? batch() : m_unit, .probes = probes() };
        if( m_stage == stage::trace )
        {
            s.first_sample = m_traced;
            s.samples = std::min( samples_per_frame(), sample_count() - m_traced );
        }
        return s;
    }

    void bake_job::advance() noexcept
    {
        switch( m_stage )
        {
        case stage::raster:
        case stage::upload:
            m_traced = 0;
            m_stage = stage::trace;
            break;
        case stage::trace:
            m_traced += std::min( samples_per_frame(), sample_count() - m_traced );
            if( m_traced >= sample_count() )
            {
                m_stage = stage::finish;
            }
            break;
        case stage::finish:
            m_stage = stage::wait_readback;
            break;
        case stage::wait_readback:
        case stage::done:
            break;
        }
    }

    void bake_job::page_read() noexcept
    {
        if( m_stage != stage::wait_readback )
        {
            return;
        }
        ++m_unit;
        m_stage = first_stage();
    }

    float bake_job::progress() const noexcept
    {
        const u32 units = m_desc.pages + m_desc.probe_batches;
        if( units == 0 || m_stage == stage::done )
        {
            return 1.0f;
        }
        const float in_unit = m_stage == stage::raster || m_stage == stage::upload ? 0.0f
                              : m_stage == stage::trace ? static_cast<float>( m_traced ) / static_cast<float>( sample_count() )
                                                        : 1.0f;
        return ( static_cast<float>( m_unit ) + in_unit ) / static_cast<float>( units );
    }
}
