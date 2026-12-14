#include "ne/scene/simulation.h"

#include "ne/core/assert.h"

#include <algorithm>
#include <cmath>

namespace ne::scene
{
    simulation::simulation( const simulation_desc& desc )
        : m_desc( desc )
    {
        NE_ASSERT( desc.step > 0.0 );
        NE_ASSERT( desc.max_steps_per_frame > 0 );
    }

    void simulation::set_time_scale( double scale ) noexcept
    {
        NE_ASSERT( scale >= 0.0 );
        m_time_scale = std::max( scale, 0.0 );
    }

    simulation_frame simulation::advance( double real_delta )
    {
        simulation_frame frame{ .step = m_desc.step };
        m_previous_accumulator = m_accumulator;
        m_previous_alpha = m_alpha;

        if( m_paused )
        {
            if( m_single_step )
            {
                m_single_step = false;
                frame.steps = 1;
                ++m_step_count;
            }
            frame.alpha = m_alpha;
            return frame;
        }
        m_single_step = false;

        m_accumulator += std::max( real_delta, 0.0 ) * m_time_scale;
        const double whole = std::floor( m_accumulator / m_desc.step );
        u32 steps = static_cast<u32>( std::min( whole, static_cast<double>( m_desc.max_steps_per_frame ) ) );
        m_accumulator -= static_cast<double>( steps ) * m_desc.step;
        if( m_accumulator >= m_desc.step )
        {
            // 上限を超えた分は捨てる(処理落ちが続いても遅れを追いかけ続けない)。端数だけを残す
            m_accumulator = std::fmod( m_accumulator, m_desc.step );
        }
        m_accumulator = std::max( m_accumulator, 0.0 );   // 引き算の丸め誤差で負にしない

        m_step_count += steps;
        m_alpha = static_cast<float>( std::clamp( m_accumulator / m_desc.step, 0.0, 1.0 ) );

        frame.steps = steps;
        frame.alpha = m_alpha;
        return frame;
    }

    void simulation::skip( const simulation_frame& frame ) noexcept
    {
        NE_ASSERT( frame.steps <= m_step_count );
        m_step_count -= std::min<u64>( frame.steps, m_step_count );
        m_accumulator = m_previous_accumulator;
        m_alpha = m_previous_alpha;
    }

    double simulation::render_time() const noexcept
    {
        if( m_step_count == 0 )
        {
            return 0.0;   // まだ1ステップも進めていない(前の状態と現在の状態が同じ)
        }
        return time() - ( 1.0 - static_cast<double>( m_alpha ) ) * m_desc.step;
    }
}
