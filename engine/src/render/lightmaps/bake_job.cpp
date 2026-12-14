#include "render/lightmaps/bake_job.h"

#include <algorithm>

namespace ne::render::lightmaps
{
    bake_job::bake_job( u32 pages, u32 samples, u32 samples_per_frame ) noexcept
        : m_page_count( pages ), m_samples( std::max( samples, 1u ) ), m_samples_per_frame( std::max( samples_per_frame, 1u ) ),
          m_stage( pages == 0 ? stage::done : stage::raster )
    {
    }

    bake_job::step bake_job::next() const noexcept
    {
        step s{ .kind = m_stage, .page = m_page };
        if( m_stage == stage::trace )
        {
            s.first_sample = m_traced;
            s.samples = std::min( m_samples_per_frame, m_samples - m_traced );
        }
        return s;
    }

    void bake_job::advance() noexcept
    {
        switch( m_stage )
        {
        case stage::raster:
            m_traced = 0;
            m_stage = stage::trace;
            break;
        case stage::trace:
            m_traced += std::min( m_samples_per_frame, m_samples - m_traced );
            if( m_traced >= m_samples )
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
        ++m_page;
        m_stage = m_page < m_page_count ? stage::raster : stage::done;
    }

    float bake_job::progress() const noexcept
    {
        if( m_page_count == 0 || m_stage == stage::done )
        {
            return 1.0f;
        }
        const float in_page = m_stage == stage::raster ? 0.0f
                              : m_stage == stage::trace ? static_cast<float>( m_traced ) / static_cast<float>( m_samples )
                                                        : 1.0f;
        return ( static_cast<float>( m_page ) + in_page ) / static_cast<float>( m_page_count );
    }
}
