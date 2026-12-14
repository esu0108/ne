// ui::interaction のポインタ(interaction_parts.h)

#include "ui/interaction_parts.h"

#include <algorithm>

namespace ne::ui::detail
{
    using platform::mouse_button;

    void pointer_tracker::forget_dead()
    {
        if( m_press.valid() && !m_doc.alive( m_press ) )
        {
            m_press = {};
            m_dragging = false;
        }
        std::erase_if( m_hover_path, [ & ]( node n ) { return !m_doc.alive( n ); } );
        if( m_right_press.valid() && !m_doc.alive( m_right_press ) )
        {
            m_right_press = {};
        }
    }

    void pointer_tracker::press( const platform::pointer_event& e, const platform::input_state& input, float time )
    {
        const node target = m_doc.hit_test( e.position );
        m_sink.emit( event_type::press, target, input_source::pointer, e.position, e.button );
        if( e.button == mouse_button::left )
        {
            m_press = target;
            m_press_draggable = false;
            for( node p = target; p.valid(); p = m_doc.parent( p ) )
            {
                m_press_draggable |= m_doc.visual( p ).draggable;
            }
            m_press_position = e.position;
            m_last_cursor = e.position;
            m_dragging = false;
            m_focus.press_at( target );
            // 同じ要素を、間隔と位置の差の中で続けて押したらダブルクリック(3 回目は新しい1回目)
            const glm::vec2 moved = glm::abs( e.position - m_last_press.position );
            if( !m_last_press.used && target.valid() && target == m_last_press.target && time - m_last_press.time <= input.double_click_time &&
                moved.x <= input.double_click_distance && moved.y <= input.double_click_distance )
            {
                m_sink.emit( event_type::double_click, target, input_source::pointer, e.position );
                m_last_press.used = true;
            }
            else
            {
                m_last_press = { .target = target, .time = time, .position = e.position, .used = false };
            }
        }
        else if( e.button == mouse_button::right )
        {
            m_right_press = target;
            m_right_press_position = e.position;
        }
    }

    void pointer_tracker::release( const platform::pointer_event& e )
    {
        const float scale = std::max( m_doc.scale(), 1e-6f );
        const node target = m_doc.hit_test( e.position );
        m_sink.emit( event_type::release, target, input_source::pointer, e.position, e.button );
        if( e.button == mouse_button::right )
        {
            // 右クリックのメニュー(Windows と同じく離したとき)
            if( m_right_press.valid() )
            {
                const bool still = glm::length( e.position - m_right_press_position ) <= m_settings.drag_threshold * scale;
                const node requested = still ? m_right_press : common_ancestor( m_doc, m_right_press, target );
                if( requested.valid() )
                {
                    m_sink.emit( event_type::context_menu, requested, input_source::pointer, e.position, mouse_button::right );
                }
            }
            m_right_press = {};
        }
        if( e.button == mouse_button::left && m_press.valid() )
        {
            if( m_dragging )
            {
                m_sink.emit( event_type::drag_end, m_press, input_source::pointer, e.position );
            }
            else
            {
                // ほとんど動いていなければ押した要素へ(素早く押すと、離すときに隣の隙間へ少しずれることがある)。
                // 動いたなら、押した要素と離した要素の共通の先祖へ(画像の上で押して、同じボタンの余白で離してもボタンに届く)
                const bool still = glm::length( e.position - m_press_position ) <= m_settings.drag_threshold * scale;
                const node clicked = still ? m_press : common_ancestor( m_doc, m_press, target );
                if( clicked.valid() && clicked != m_doc.root() )
                {
                    m_sink.emit( event_type::click, clicked, input_source::pointer, e.position );
                }
            }
            m_press = {};
            m_dragging = false;
        }
    }

    void pointer_tracker::drag( const platform::input_state& input )
    {
        const float scale = std::max( m_doc.scale(), 1e-6f );
        if( m_press.valid() && input.down( mouse_button::left ) )
        {
            // ドラッグできない要素は、押したあと動いても(素早く次を押すときによくある)クリックのまま
            if( !m_dragging && m_press_draggable && glm::length( input.cursor - m_press_position ) > m_settings.drag_threshold * scale )
            {
                m_dragging = true;
                m_sink.emit( event_type::drag_start, m_press, input_source::pointer, m_press_position );
                m_last_cursor = m_press_position;
            }
            if( m_dragging && input.cursor != m_last_cursor )
            {
                m_drag_delta = input.cursor - m_last_cursor;
                m_sink.emit( event_type::drag, m_press, input_source::pointer, input.cursor, mouse_button::left, m_drag_delta );
            }
        }
        m_last_cursor = input.cursor;
    }

    void pointer_tracker::update_hover( node target, glm::vec2 position )
    {
        std::vector<node> path;
        for( node p = target; p.valid(); p = m_doc.parent( p ) )
        {
            path.push_back( p );
        }
        for( const node old : m_hover_path )
        {
            if( std::find( path.begin(), path.end(), old ) == path.end() && m_doc.alive( old ) )
            {
                m_sink.emit( event_type::pointer_leave, old, input_source::pointer, position );
            }
        }
        for( auto it = path.rbegin(); it != path.rend(); ++it )   // 先祖から
        {
            if( std::find( m_hover_path.begin(), m_hover_path.end(), *it ) == m_hover_path.end() )
            {
                m_sink.emit( event_type::pointer_enter, *it, input_source::pointer, position );
            }
        }
        m_hover = target;
        m_hover_path = std::move( path );
    }
}
