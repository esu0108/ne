// ui::interaction 本体: 問い合わせ、1 フレームの順、要素の状態。役割ごとの中身は interaction_parts.h と
// interaction_pointer.cpp / interaction_focus.cpp / interaction_scroll.cpp

#include "ne/ui/interaction.h"

#include "ui/interaction_parts.h"

#include <algorithm>

namespace ne::ui
{
    using platform::mouse_button;

    namespace detail
    {
        node common_ancestor( const document& doc, node a, node b ) noexcept
        {
            for( node p = a; p.valid(); p = doc.parent( p ) )
            {
                if( doc.within( b, p ) )
                {
                    return p;
                }
            }
            return {};
        }

        void event_sink::emit( event_type type, node target, input_source source, glm::vec2 position, mouse_button button, glm::vec2 delta )
        {
            events.push_back( { .type = type, .target = target, .source = source, .button = button, .position = position, .delta = delta,
                                .index = static_cast<u32>( events.size() ) } );
            handled.push_back( 0 );
        }

        // ウィジェットをまとめて持つ(作る順 = 参照する順)
        struct interaction_parts
        {
            interaction_parts( document& doc, const interaction_settings& settings )
                : scroll( doc, settings ), bars( doc, settings, scroll ), focus( doc, settings, sink, scroll ), pointer( doc, settings, sink, focus )
            {
            }

            event_sink sink;
            scroll_controller scroll;
            scrollbar_controller bars;
            focus_navigator focus;
            pointer_tracker pointer;
        };
    }

    namespace
    {
        // このフレームの、処理済みでない type のイベントのうち n か子孫で起きたもの
        const event* find_event( const document& doc, const detail::event_sink& sink, event_type type, node n ) noexcept
        {
            for( const event& e : sink.events )
            {
                if( e.type == type && !sink.handled[ e.index ] && doc.within( e.target, n ) )
                {
                    return &e;
                }
            }
            return nullptr;
        }
    }

    interaction::interaction( document& doc, const interaction_settings& options )
        : m_doc( doc ), m_settings( options ), m_parts( std::make_unique<detail::interaction_parts>( doc, m_settings ) )
    {
    }

    interaction::~interaction() = default;

    // --- 問い合わせ ---

    std::span<const event> interaction::events() const noexcept
    {
        return m_parts->sink.events;
    }

    void interaction::handle( const event& e ) noexcept
    {
        detail::event_sink& sink = m_parts->sink;
        if( e.index < sink.handled.size() && sink.events[ e.index ].type == e.type && sink.events[ e.index ].target == e.target )
        {
            sink.handled[ e.index ] = 1;
        }
    }

    bool interaction::handled( const event& e ) const noexcept
    {
        const detail::event_sink& sink = m_parts->sink;
        return e.index < sink.handled.size() && sink.handled[ e.index ] != 0 && sink.events[ e.index ].type == e.type;
    }

    bool interaction::hovered( node n ) const noexcept
    {
        const std::vector<node>& path = m_parts->pointer.hover_path();
        return std::find( path.begin(), path.end(), n ) != path.end();
    }

    bool interaction::pressed( node n ) const noexcept
    {
        return m_doc.within( m_parts->pointer.press_target(), n ) ||
               ( m_parts->focus.activate_held() && m_doc.within( m_parts->focus.focus(), n ) );
    }

    bool interaction::clicked( node n ) const noexcept
    {
        return find_event( m_doc, m_parts->sink, event_type::click, n ) != nullptr;
    }

    bool interaction::double_clicked( node n ) const noexcept
    {
        return find_event( m_doc, m_parts->sink, event_type::double_click, n ) != nullptr;
    }

    bool interaction::dragging( node n ) const noexcept
    {
        return m_parts->pointer.dragging() && m_doc.within( m_parts->pointer.press_target(), n );
    }

    std::optional<event> interaction::context_requested( node n ) const noexcept
    {
        if( const event* e = find_event( m_doc, m_parts->sink, event_type::context_menu, n ) )
        {
            return *e;
        }
        return std::nullopt;
    }

    glm::vec2 interaction::drag_delta() const noexcept
    {
        return m_parts->pointer.drag_delta();
    }

    bool interaction::cancelled() const noexcept
    {
        const detail::event_sink& sink = m_parts->sink;
        return std::ranges::any_of( sink.events, [ & ]( const event& e ) { return e.type == event_type::cancel && !sink.handled[ e.index ]; } );
    }

    node interaction::hover_target() const noexcept
    {
        return m_parts->pointer.hover();
    }

    node interaction::press_target() const noexcept
    {
        return m_parts->pointer.press_target();
    }

    bool interaction::capturing() const noexcept
    {
        return m_parts->pointer.press_target().valid() || m_parts->bars.capturing();
    }

    node interaction::focus() const noexcept
    {
        return m_parts->focus.focus();
    }

    bool interaction::focus_within( node n ) const noexcept
    {
        return m_doc.within( m_parts->focus.focus(), n );
    }

    bool interaction::focus_visible() const noexcept
    {
        return m_parts->focus.visible();
    }

    void interaction::set_focus( node n, input_source source )
    {
        m_parts->focus.set( n, source );
    }

    void interaction::set_focus_scope( node n ) noexcept
    {
        m_parts->focus.set_scope( n );
    }

    node interaction::focus_scope() const noexcept
    {
        const node n = m_parts->focus.scope();
        return n.valid() && m_doc.alive( n ) ? n : node{};
    }

    void interaction::blur() noexcept
    {
        m_parts->focus.blur();
    }

    bool interaction::blur_pending() const noexcept
    {
        return m_parts->focus.blur_pending();
    }

    bool interaction::animating() const noexcept
    {
        return m_parts->scroll.animating();
    }

    void interaction::shift_scroll( node n, glm::vec2 delta )
    {
        m_parts->scroll.shift( n, delta );
    }

    platform::cursor_shape interaction::cursor() const noexcept
    {
        if( m_parts->bars.over_bar() )
        {
            return platform::cursor_shape::arrow;   // スクロールバーの上
        }
        const node press = m_parts->pointer.press_target();
        const node from = press.valid() ? press : m_parts->pointer.hover();   // 押している間は押した要素の形のまま
        for( node p = from; p.valid(); p = m_doc.parent( p ) )
        {
            if( const auto& shape = m_doc.visual( p ).cursor )
            {
                return *shape;
            }
        }
        return platform::cursor_shape::arrow;
    }

    // --- app::input_focus に渡すレイヤーの形 ---

    bool interaction::wants_pointer() const noexcept
    {
        if( capturing() || m_parts->bars.over_bar() )
        {
            return true;
        }
        const node over = m_parts->pointer.hover();
        return over.valid() && over != m_doc.root();   // ルートは画面全体なので「何も無い所」
    }

    bool interaction::wants_keyboard() const noexcept
    {
        if( focus_scope().valid() )
        {
            return true;
        }
        const node f = focus();
        return f.valid() && m_doc.alive( f ) && m_doc.visual( f ).text_input;
    }

    std::optional<rect> interaction::text_input_area() const
    {
        return m_doc.text_input_area();
    }

    bool interaction::committed_composition() const
    {
        return m_doc.committed_composition();
    }

    // --- 1 フレーム ---

    void interaction::process( const platform::input_state& input, std::span<const platform::gamepad_state> gamepads, float delta_time )
    {
        m_frame_input = input;
        m_frame_delta = delta_time;
        detail::interaction_parts& p = *m_parts;
        p.sink.clear();
        p.pointer.begin_frame();

        // 消えた要素を手放す(頼まれていればフォーカスを外す)
        p.pointer.forget_dead();
        p.focus.forget_dead();
        p.bars.forget_dead();
        m_time += std::max( delta_time, 0.0f );

        // ボタンのイベント(起きた順に、そのときの位置で)。スクロールバーを押した・離したなら下の要素には届けない
        for( const platform::pointer_event& e : input.pointer_events )
        {
            if( e.button == mouse_button::left && ( e.down ? p.bars.press( e.position ) : p.bars.release() ) )
            {
                continue;
            }
            if( e.down )
            {
                p.pointer.press( e, input, m_time );
            }
            else
            {
                p.pointer.release( e );
            }
        }
        p.pointer.drag( input );        // 押している間(外へ出ても続く)
        p.bars.track( input, delta_time );   // つまみのドラッグ、溝の繰り返し

        // 乗っている要素(スクロールバーの上なら、スクロールする要素に乗っているとみなす)
        p.bars.update_hover( input, p.pointer.press_target().valid() );
        const node bar_hover = p.bars.hovered_target();
        const node bar_drag = p.bars.drag_target();
        const node hover = !input.cursor_inside  ? node{}
                           : bar_hover.valid() ? bar_hover
                           : bar_drag.valid()  ? bar_drag
                                               : m_doc.hit_test( input.cursor );
        p.pointer.update_hover( hover, input.cursor );

        if( ( input.wheel != 0.0f || input.wheel_horizontal != 0.0f ) && hover.valid() )
        {
            p.scroll.by_wheel( hover, glm::vec2( input.wheel_horizontal, input.wheel ) );
        }
        p.focus.process( input, gamepads, delta_time, hover );   // 右クリックのキー、移動、決定・戻る
        p.scroll.step( delta_time );
        update_states();
    }

    void interaction::update_states()
    {
        const auto mark = [ & ]( std::vector<node>& marked, std::vector<node> now, state_flags flag ) {
            for( const node n : marked )
            {
                if( std::find( now.begin(), now.end(), n ) == now.end() )
                {
                    m_doc.set_state( n, flag, false );
                }
            }
            for( const node n : now )
            {
                m_doc.set_state( n, flag, true );   // 付いていれば何もしない
            }
            marked = std::move( now );
        };
        mark( m_hover_marked, m_parts->pointer.hover_path(), state_bit::hover );

        const auto path_from = [ & ]( node from ) {
            std::vector<node> path;
            for( node n = from; n.valid(); n = m_doc.parent( n ) )
            {
                path.push_back( n );
            }
            return path;
        };
        const node press = m_parts->pointer.press_target();
        const node pressed_from = press.valid() ? press : ( m_parts->focus.activate_held() ? m_parts->focus.focus() : node{} );
        mark( m_pressed_marked, path_from( pressed_from ), state_bit::pressed );

        const node current = m_parts->focus.focus();
        const node focus_node = current.valid() && m_doc.alive( current ) ? current : node{};
        mark( m_focus_within_marked, path_from( focus_node ), state_bit::focus_within );
        const bool visible = m_parts->focus.visible();
        if( focus_node != m_focus_marked || ( focus_node.valid() && visible != m_focus_visible_marked ) )
        {
            if( m_focus_marked.valid() )
            {
                m_doc.set_state( m_focus_marked, state_bit::focus | state_bit::focus_visible, false );
            }
            if( focus_node.valid() )
            {
                m_doc.set_state( focus_node, state_bit::focus, true );
                m_doc.set_state( focus_node, state_bit::focus_visible, visible );
            }
            m_focus_marked = focus_node;
            m_focus_visible_marked = visible;
        }
    }
}
