// ui::interaction のスクロールとスクロールバー(interaction_parts.h)

#include "ui/interaction_parts.h"

#include "ne/core/math.h"

#include <algorithm>

namespace ne::ui::detail
{
    using platform::mouse_button;

    namespace
    {
        // 1 画面分の長さ(論理ピクセル)。前の画面と少し重ねて 90%
        float page_length( const rect& view, int axis, float scale ) noexcept
        {
            return std::max( ( view.max[ axis ] - view.min[ axis ] ) / scale * 0.9f, 1.0f );
        }
    }

    // --- スクロール ---

    // n が見えるよう、スクロールする先祖をずらす(内側から順に)
    void scroll_controller::into_view( node n )
    {
        const float scale = std::max( m_doc.scale(), 1e-6f );
        for( node p = m_doc.parent( n ); p.valid(); p = m_doc.parent( p ) )
        {
            if( !m_doc.layout( p ).overflow.scrolls() )
            {
                continue;
            }
            const rect target_box = m_doc.bounds( n );
            const rect view = m_doc.content_bounds( p );
            glm::vec2 offset( 0.0f );
            for( int axis = 0; axis < 2; ++axis )
            {
                if( target_box.min[ axis ] < view.min[ axis ] )
                {
                    offset[ axis ] = target_box.min[ axis ] - view.min[ axis ];
                }
                else if( target_box.max[ axis ] > view.max[ axis ] )
                {
                    offset[ axis ] = std::min( target_box.max[ axis ] - view.max[ axis ], target_box.min[ axis ] - view.min[ axis ] );
                }
            }
            if( offset != glm::vec2( 0.0f ) )
            {
                to( p, m_doc.scroll( p ) + offset / scale );   // bounds は今の位置のもの
            }
        }
    }

    void scroll_controller::by_wheel( node target_node, glm::vec2 notches )
    {
        for( node p = target_node; p.valid(); p = m_doc.parent( p ) )
        {
            if( !m_doc.layout( p ).overflow.scrolls() )
            {
                continue;
            }
            const glm::vec2 range = m_doc.scroll_range( p );
            // 縦にずらせなければ、縦のホイールで横にずらす
            glm::vec2 amount( notches.x, range.y > 0.0f ? -notches.y : 0.0f );
            if( range.y <= 0.0f && range.x > 0.0f && notches.x == 0.0f )
            {
                amount.x = -notches.y;
            }
            if( shift_target( p, amount * m_settings.wheel_step ) )
            {
                return;
            }
            // 端まで来ていれば外側へ回す
        }
    }

    // 続けてずらしたら、途中の位置ではなく行き先から足す(速く回すと速く進む)
    bool scroll_controller::shift_target( node n, glm::vec2 amount )
    {
        const glm::vec2 from = target( n );
        const glm::vec2 next = glm::clamp( from + amount, glm::vec2( 0.0f ), m_doc.scroll_range( n ) );
        if( next == from )
        {
            return false;
        }
        to( n, next );
        return true;
    }

    bool scroll_controller::scrollable( node n ) const noexcept
    {
        return m_doc.layout( n ).overflow.scrolls() && m_doc.scroll_range( n ) != glm::vec2( 0.0f );
    }

    void scroll_controller::by_amount( node from, glm::vec2 amount )
    {
        for( node p = from; p.valid(); p = m_doc.parent( p ) )
        {
            if( scrollable( p ) && shift_target( p, amount ) )
            {
                return;
            }
        }
    }

    void scroll_controller::by_page( node from, float direction )
    {
        const float scale = std::max( m_doc.scale(), 1e-6f );
        for( node p = from; p.valid(); p = m_doc.parent( p ) )
        {
            if( scrollable( p ) && shift_target( p, glm::vec2( 0.0f, direction * page_length( m_doc.content_bounds( p ), 1, scale ) ) ) )
            {
                return;
            }
        }
    }

    glm::vec2 scroll_controller::target( node n ) const noexcept
    {
        for( const animation& a : m_scrolls )
        {
            if( a.target == n )
            {
                return a.to;
            }
        }
        return m_doc.scroll( n );
    }

    void scroll_controller::to( node n, glm::vec2 offset )
    {
        offset = glm::clamp( offset, glm::vec2( 0.0f ), m_doc.scroll_range( n ) );
        if( m_settings.smooth_scroll_time <= 0.0f )
        {
            m_doc.set_scroll( n, offset );
            stop( n );
            return;
        }
        for( animation& a : m_scrolls )
        {
            if( a.target == n )
            {
                a.to = offset;
                return;
            }
        }
        m_scrolls.push_back( { .target = n, .to = offset, .last = m_doc.scroll( n ) } );
    }

    void scroll_controller::shift( node n, glm::vec2 delta )
    {
        if( delta == glm::vec2( 0.0f ) )
        {
            return;
        }
        m_doc.set_scroll( n, m_doc.scroll( n ) + delta );
        for( animation& a : m_scrolls )
        {
            if( a.target == n )
            {
                a.to += delta;
                a.last = m_doc.scroll( n );
            }
        }
    }

    void scroll_controller::stop( node n )
    {
        std::erase_if( m_scrolls, [ & ]( const animation& a ) { return a.target == n; } );
    }

    // 行き先へ指数的に近づける(フレームの速さによらず同じ動き)
    void scroll_controller::step( float delta_time )
    {
        const float k = math::damp_factor( delta_time, m_settings.smooth_scroll_time );
        std::erase_if( m_scrolls, [ & ]( animation& a ) {
            if( !m_doc.alive( a.target ) )
            {
                return true;
            }
            const glm::vec2 now = m_doc.scroll( a.target );
            if( glm::any( glm::greaterThan( glm::abs( now - a.last ), glm::vec2( 0.01f ) ) ) )
            {
                return true;   // ゲームが動かした
            }
            a.to = glm::clamp( a.to, glm::vec2( 0.0f ), m_doc.scroll_range( a.target ) );   // 中身が減ったかもしれない
            glm::vec2 next = now + ( a.to - now ) * k;
            const bool done = glm::all( glm::lessThan( glm::abs( a.to - next ), glm::vec2( 0.25f ) ) );
            if( done )
            {
                next = a.to;
            }
            m_doc.set_scroll( a.target, next );
            a.last = m_doc.scroll( a.target );
            return done;
        } );
    }

    // --- スクロールバー ---

    void scrollbar_controller::forget_dead()
    {
        if( m_drag && !m_doc.alive( m_drag->target ) )
        {
            m_drag.reset();
        }
        if( m_track && !m_doc.alive( m_track->target ) )
        {
            m_track.reset();
        }
    }

    bool scrollbar_controller::press( glm::vec2 position )
    {
        const scrollbar_hit hit = m_doc.hit_test_scrollbar( position );
        if( !hit.target.valid() )
        {
            return false;
        }
        const auto parts = m_doc.scrollbar( hit.target, hit.axis );
        if( !parts )
        {
            return true;
        }
        const int axis = hit.axis;
        if( hit.thumb )
        {
            m_drag = drag{ .target = hit.target, .axis = axis, .grab = position[ axis ] - parts->thumb.min[ axis ] };
            m_scroll.stop( hit.target );
            return true;
        }
        // 溝: つまみの方へ1画面分。押し続けると繰り返す
        const track_press t{ .target = hit.target,
                             .axis = axis,
                             .direction = position[ axis ] < parts->thumb.min[ axis ] ? -1.0f : 1.0f };
        step_track( t, position );
        m_track = t;
        m_track->repeat.start( m_settings.repeat_delay );
        return true;
    }

    bool scrollbar_controller::release()
    {
        if( !m_drag && !m_track )
        {
            return false;
        }
        m_drag.reset();
        m_track.reset();
        return true;
    }

    void scrollbar_controller::step_track( const track_press& t, glm::vec2 cursor )
    {
        const auto parts = m_doc.scrollbar( t.target, t.axis );
        if( !parts )
        {
            return;
        }
        const int axis = t.axis;
        const float scale = std::max( m_doc.scale(), 1e-6f );
        const glm::vec2 range = m_doc.scroll_range( t.target );
        glm::vec2 to = m_scroll.target( t.target );
        // 行き先でのつまみの位置(滑らかなスクロールの途中でも、行き先で判断する)
        const float thumb_length = parts->thumb.max[ axis ] - parts->thumb.min[ axis ];
        const float room = ( parts->track.max[ axis ] - parts->track.min[ axis ] ) - thumb_length;
        const float thumb_start = parts->track.min[ axis ] + ( range[ axis ] > 0.0f ? to[ axis ] / range[ axis ] * room : 0.0f );
        const bool reached = t.direction > 0.0f ? cursor[ axis ] < thumb_start + thumb_length : cursor[ axis ] >= thumb_start;
        if( reached )
        {
            return;   // つまみがカーソルに届いた
        }
        to[ axis ] = std::clamp( to[ axis ] + t.direction * page_length( m_doc.content_bounds( t.target ), axis, scale ), 0.0f, range[ axis ] );
        m_scroll.to( t.target, to );
    }

    void scrollbar_controller::track( const platform::input_state& input, float delta_time )
    {
        // つまみのドラッグ: 押した位置がつまみについてくるようにずらす
        if( m_drag )
        {
            const auto parts = m_doc.scrollbar( m_drag->target, m_drag->axis );
            if( !input.down( mouse_button::left ) || !parts )
            {
                m_drag.reset();   // 離した通知を取りこぼしたか、ずらせなくなった
            }
            else
            {
                const int axis = m_drag->axis;
                const float room = ( parts->track.max[ axis ] - parts->track.min[ axis ] ) - ( parts->thumb.max[ axis ] - parts->thumb.min[ axis ] );
                const float t = room > 0.0f ? ( input.cursor[ axis ] - m_drag->grab - parts->track.min[ axis ] ) / room : 0.0f;
                glm::vec2 offset = m_doc.scroll( m_drag->target );
                offset[ axis ] = std::clamp( t, 0.0f, 1.0f ) * m_doc.scroll_range( m_drag->target )[ axis ];
                m_doc.set_scroll( m_drag->target, offset );
            }
        }

        // 溝を押し続けている
        if( m_track )
        {
            if( !input.down( mouse_button::left ) )
            {
                m_track.reset();   // 離した通知を取りこぼした
            }
            else
            {
                for( u32 i = m_track->repeat.advance( delta_time, m_settings.repeat_interval ); i > 0; --i )
                {
                    step_track( *m_track, input.cursor );
                }
            }
        }
    }

    void scrollbar_controller::update_hover( const platform::input_state& input, bool pressing_element )
    {
        m_hover = !m_drag && !pressing_element && input.cursor_inside ? m_doc.hit_test_scrollbar( input.cursor ) : scrollbar_hit{};

        scrollbar_hit drawn;
        scrollbar_state state = scrollbar_state::normal;
        if( m_drag )
        {
            drawn = { .target = m_drag->target, .axis = m_drag->axis };
            state = scrollbar_state::dragging;
        }
        else if( m_hover.target.valid() )
        {
            drawn = m_hover;
            state = scrollbar_state::hovered;
        }
        if( m_drawn.target.valid() && ( m_drawn.target != drawn.target || m_drawn.axis != drawn.axis ) )
        {
            m_doc.set_scrollbar_state( m_drawn.target, m_drawn.axis, scrollbar_state::normal );
        }
        if( drawn.target.valid() )
        {
            m_doc.set_scrollbar_state( drawn.target, drawn.axis, state );
        }
        m_drawn = drawn;
    }
}
