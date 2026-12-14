#include "timeline_view.h"

#include "ne/core/math.h"

#include <algorithm>
#include <cmath>

namespace ne::editor
{
    void timeline_view::set_content_end( float end ) noexcept
    {
        m_end = std::max( end, 1e-3f );
        if( !m_animating )
        {
            set( m_start, m_span );
        }
    }

    float timeline_view::clamp_start( float from, float width ) const noexcept
    {
        return std::clamp( from, -width * 0.5f, std::max( m_end - width * 0.5f, -width * 0.5f ) );
    }

    void timeline_view::set( float from, float width ) noexcept
    {
        m_span = m_target_span = std::max( width, 1e-6f );
        m_start = m_target_start = clamp_start( from, m_span );
        m_animating = false;
        m_anchor_time.reset();
    }

    void timeline_view::fit( bool animate ) noexcept
    {
        if( animate )
        {
            animate_to( -m_end * 0.01f, m_end * 1.02f );
        }
        else
        {
            set( -m_end * 0.01f, m_end * 1.02f );
        }
    }

    void timeline_view::zoom( float fraction, float notches ) noexcept
    {
        const float at = m_start + fraction * m_span;   // 今見えている所(アニメーションの途中でも)
        const float width = std::clamp( m_target_span * std::pow( zoom_step, notches ), m_end * 0.001f, m_end * 1.5f );
        animate_to( at - fraction * width, width );
    }

    // 今の範囲 (s0, w0) から目標 (s1, w1) へ。両方で画面の同じ位置にある時刻 x(動かない点)を保って幅を変える:
    // (x - s0) / w0 = (x - s1) / w1
    void timeline_view::animate_to( float from, float width ) noexcept
    {
        m_target_span = std::max( width, 1e-6f );
        m_target_start = clamp_start( from, m_target_span );
        if( std::abs( m_span - m_target_span ) > m_span * 1e-4f )
        {
            const float x = ( m_target_start * m_span - m_start * m_target_span ) / ( m_span - m_target_span );
            m_anchor_time = x;
            m_anchor_fraction = ( x - m_start ) / m_span;
        }
        else
        {
            m_anchor_time.reset();
        }
        m_animating = true;
    }

    bool timeline_view::advance( float delta_time ) noexcept
    {
        if( !m_animating )
        {
            return false;
        }
        m_span = math::damp_log( m_span, m_target_span, delta_time, time_constant );
        m_start = m_anchor_time ? *m_anchor_time - m_anchor_fraction * m_span : math::damp( m_start, m_target_start, delta_time, time_constant );
        const bool span_done = std::abs( m_span - m_target_span ) <= m_target_span * 1e-3f;
        const bool start_done = std::abs( m_start - m_target_start ) <= m_target_span * 1e-3f;
        if( span_done && start_done )
        {
            m_start = m_target_start;
            m_span = m_target_span;
            m_animating = false;
            m_anchor_time.reset();
        }
        return true;
    }
}
