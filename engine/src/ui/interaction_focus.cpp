// ui::interaction のフォーカス(interaction_parts.h)

#include "ui/interaction_parts.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace ne::ui::detail
{
    using platform::gamepad_button;
    using platform::key;

    void focus_navigator::forget_dead()
    {
        if( m_scope.valid() && !m_doc.alive( m_scope ) )
        {
            m_scope = {};
        }
        if( m_focus.valid() && !m_doc.alive( m_focus ) )
        {
            m_focus = {};
            m_activate_held = false;
        }
        if( m_blur_pending )
        {
            m_blur_pending = false;
            set( {}, input_source::pointer );
        }
    }

    node focus_navigator::focusable_ancestor( node n ) const noexcept
    {
        for( node p = n; p.valid(); p = m_doc.parent( p ) )
        {
            if( m_doc.visual( p ).focusable )
            {
                return p;
            }
        }
        return {};
    }

    void focus_navigator::press_at( node target )
    {
        const node n = focusable_ancestor( target );
        if( m_scope.valid() && !m_doc.within( n, m_scope ) )
        {
            return;   // 範囲の外か何も無い所: 選んでいる要素のまま
        }
        set( n, input_source::pointer );
    }

    void focus_navigator::set( node n, input_source source )
    {
        if( n.valid() && !m_doc.alive( n ) )
        {
            n = {};
        }
        m_visible = n.valid() && source != input_source::pointer;
        if( n == m_focus )
        {
            return;
        }
        if( m_focus.valid() && m_doc.alive( m_focus ) )
        {
            m_sink.emit( event_type::blur, m_focus, source );
        }
        m_focus = n;
        m_activate_held = false;
        if( n.valid() )
        {
            m_sink.emit( event_type::focus, n, source );
            if( source != input_source::pointer )
            {
                m_scroll.into_view( n );
            }
        }
    }

    template <class F>
    void focus_navigator::visit_displayed( F&& visit ) const
    {
        std::vector<node> stack{ m_scope.valid() ? m_scope : m_doc.root() };
        while( !stack.empty() )
        {
            const node n = stack.back();
            stack.pop_back();
            if( m_doc.layout( n ).display == display::none )
            {
                continue;
            }
            visit( n );
            // 子を逆順に積んで、前から取り出す
            const std::size_t first = stack.size();
            for( node c = m_doc.first_child( n ); c.valid(); c = m_doc.next_sibling( c ) )
            {
                stack.push_back( c );
            }
            std::reverse( stack.begin() + static_cast<std::ptrdiff_t>( first ), stack.end() );
        }
    }

    // 要素の順(前順)にフォーカスできる要素を集める。大きさの無い要素・見えない要素(visibility)は除く
    void focus_navigator::collect_focusable( std::vector<node>& out ) const
    {
        out.clear();
        visit_displayed( [ & ]( node n ) {
            if( m_doc.visual( n ).focusable && !m_doc.bounds( n ).empty() && m_doc.visible( n ) )
            {
                out.push_back( n );
            }
        } );
    }

    void focus_navigator::move_in_order( bool backward, input_source source )
    {
        std::vector<node> candidates;
        collect_focusable( candidates );
        if( candidates.empty() )
        {
            return;
        }
        const auto it = std::find( candidates.begin(), candidates.end(), m_focus );
        std::size_t index = 0;
        if( it == candidates.end() )
        {
            index = backward ? candidates.size() - 1 : 0;
        }
        else
        {
            const std::size_t current = static_cast<std::size_t>( it - candidates.begin() );
            index = backward ? ( current + candidates.size() - 1 ) % candidates.size() : ( current + 1 ) % candidates.size();
        }
        set( candidates[ index ], source );
    }

    // 指した方向で一番近い要素(画面上の位置で探す)。距離 = 向きの方向の隙間 + 直交する方向の隙間 × 2
    void focus_navigator::move( direction dir, input_source source )
    {
        if( ( dir == direction::left || dir == direction::right ) && m_focus.valid() && m_doc.alive( m_focus ) && m_doc.visual( m_focus ).adjustable )
        {
            m_visible = true;
            m_sink.emit( event_type::adjust, m_focus, source, {}, platform::mouse_button::left, glm::vec2( dir == direction::right ? 1.0f : -1.0f, 0.0f ) );
            return;
        }
        std::vector<node> candidates;
        collect_focusable( candidates );
        if( candidates.empty() )
        {
            return;
        }
        if( !m_focus.valid() || !m_doc.alive( m_focus ) )
        {
            set( candidates.front(), source );
            return;
        }
        const rect from = m_doc.bounds( m_focus );
        const glm::vec2 from_center = ( from.min + from.max ) * 0.5f;
        const bool horizontal = dir == direction::left || dir == direction::right;
        const float sign = dir == direction::right || dir == direction::down ? 1.0f : -1.0f;
        const int axis = horizontal ? 0 : 1;
        const int other = horizontal ? 1 : 0;

        node best;
        float best_score = std::numeric_limits<float>::max();
        for( const node c : candidates )
        {
            if( c == m_focus )
            {
                continue;
            }
            const rect to = m_doc.bounds( c );
            const glm::vec2 to_center = ( to.min + to.max ) * 0.5f;
            if( ( to_center[ axis ] - from_center[ axis ] ) * sign <= 0.5f )
            {
                continue;   // 指した向きに無い
            }
            const float gap = sign > 0.0f ? to.min[ axis ] - from.max[ axis ] : from.min[ axis ] - to.max[ axis ];
            const float side = std::max( { 0.0f, to.min[ other ] - from.max[ other ], from.min[ other ] - to.max[ other ] } );
            const float score = std::max( gap, 0.0f ) + side * 2.0f + std::abs( to_center[ other ] - from_center[ other ] ) * 0.01f;
            if( score < best_score )
            {
                best_score = score;
                best = c;
            }
        }
        if( best.valid() )
        {
            set( best, source );
        }
        else
        {
            m_visible = true;   // 動けなくても、選んでいる要素は見せる
        }
    }

    void focus_navigator::process( const platform::input_state& input, std::span<const platform::gamepad_state> gamepads, float delta_time,
                                   node hover )
    {
        open_context_menu( input, hover );
        navigation_intent intent;
        read_keyboard( input, intent );
        read_gamepads( gamepads, intent );
        step( intent, delta_time );
        activate( intent );
        scroll( intent, delta_time );
    }

    // 右クリックのメニューのキー(Shift+F10、アプリケーションキー): フォーカスのある要素の左下に出す
    void focus_navigator::open_context_menu( const platform::input_state& input, node hover )
    {
        if( !m_settings.context_menu_keys || !( input.pressed( key::apps ) || ( input.pressed( key::f10 ) && input.down( key::shift ) ) ) )
        {
            return;
        }
        if( m_focus.valid() && m_doc.alive( m_focus ) )
        {
            const rect box = m_doc.bounds( m_focus );
            m_sink.emit( event_type::context_menu, m_focus, input_source::keyboard, glm::vec2( box.min.x, box.max.y ) );
        }
        else if( hover.valid() )
        {
            m_sink.emit( event_type::context_menu, hover, input_source::keyboard, input.cursor );
        }
    }

    // 文字の入力フィールドにフォーカスがあれば、矢印キーなどは入力フィールドが使う(Tab と Esc だけ使う)
    void focus_navigator::read_keyboard( const platform::input_state& input, navigation_intent& intent ) const
    {
        if( !m_settings.keyboard_navigation && !m_scope.valid() )
        {
            return;
        }
        if( input.pressed( key::tab ) )
        {
            ( input.down( key::shift ) ? intent.previous : intent.next ) = true;
        }
        intent.cancel = input.pressed( key::escape );
        if( m_focus.valid() && m_doc.visual( m_focus ).text_input )
        {
            return;
        }
        constexpr std::pair<key, direction> arrows[] = {
            { key::left, direction::left }, { key::right, direction::right }, { key::up, direction::up }, { key::down, direction::down } };
        for( const auto& [ k, dir ] : arrows )
        {
            if( input.down( k ) )
            {
                intent.held = dir;
                break;
            }
        }
        intent.activate_pressed = input.pressed( key::enter ) || input.pressed( key::space );
        intent.activate_down = input.down( key::enter ) || input.down( key::space );
        for( const platform::text_event& e : input.text_events )   // 押し続けたときの繰り返しも入っている
        {
            if( e.type == platform::text_event::kind::key )
            {
                intent.pages += ( e.pressed_key == key::page_down ? 1 : 0 ) - ( e.pressed_key == key::page_up ? 1 : 0 );
            }
        }
    }

    // 十字キーと左スティック(キーボードの方向が優先)、A で決定、B で戻る、右スティックでスクロール
    void focus_navigator::read_gamepads( std::span<const platform::gamepad_state> gamepads, navigation_intent& intent ) const
    {
        if( !m_settings.gamepad_navigation && !m_scope.valid() )
        {
            return;
        }
        constexpr std::pair<gamepad_button, direction> dpad[] = { { gamepad_button::dpad_left, direction::left },
                                                                  { gamepad_button::dpad_right, direction::right },
                                                                  { gamepad_button::dpad_up, direction::up },
                                                                  { gamepad_button::dpad_down, direction::down } };
        for( const platform::gamepad_state& pad : gamepads )
        {
            if( !pad.connected )
            {
                continue;
            }
            direction pad_direction = direction::none;
            for( const auto& [ button, dir ] : dpad )
            {
                if( pad.down( button ) )
                {
                    pad_direction = dir;
                    break;
                }
            }
            const glm::vec2 stick = pad.left_stick;
            if( pad_direction == direction::none && glm::length( stick ) >= m_settings.stick_threshold )
            {
                pad_direction = std::abs( stick.x ) > std::abs( stick.y ) ? ( stick.x > 0.0f ? direction::right : direction::left )
                                                                         : ( stick.y > 0.0f ? direction::up : direction::down );   // スティックは上が正
            }
            if( pad_direction != direction::none && intent.held == direction::none )
            {
                intent.held = pad_direction;
                intent.source = input_source::gamepad;
            }
            if( pad.pressed( gamepad_button::a ) )
            {
                intent.activate_pressed = true;
                intent.source = input_source::gamepad;
            }
            intent.activate_down |= pad.down( gamepad_button::a );
            intent.cancel |= pad.pressed( gamepad_button::b );
            intent.scroll += glm::vec2( pad.right_stick.x, -pad.right_stick.y );   // スティックは上が正
        }
    }

    // 方向: 押した瞬間に1回、押し続けたら間を置いて繰り返す。Tab は要素の順に
    void focus_navigator::step( const navigation_intent& intent, float delta_time )
    {
        if( intent.held != m_held )
        {
            m_held = intent.held;
            m_repeat.start( m_settings.repeat_delay );
            if( intent.held != direction::none )
            {
                move( intent.held, intent.source );
            }
        }
        else if( intent.held != direction::none )
        {
            for( u32 i = m_repeat.advance( delta_time, m_settings.repeat_interval ); i > 0; --i )
            {
                move( intent.held, intent.source );
            }
        }
        if( intent.next || intent.previous )
        {
            move_in_order( intent.previous, input_source::keyboard );
        }
    }

    // 決定と戻る
    void focus_navigator::activate( const navigation_intent& intent )
    {
        if( m_focus.valid() )
        {
            if( intent.activate_pressed )
            {
                const rect box = m_doc.bounds( m_focus );
                m_activate_held = true;
                m_visible = true;
                m_sink.emit( event_type::click, m_focus, intent.source, ( box.min + box.max ) * 0.5f );
            }
            if( !intent.activate_down )
            {
                m_activate_held = false;
            }
        }
        if( intent.cancel )
        {
            m_sink.emit( event_type::cancel, m_focus, intent.source );
        }
    }

    void focus_navigator::scroll( const navigation_intent& intent, float delta_time )
    {
        if( intent.scroll == glm::vec2( 0.0f ) && intent.pages == 0 )
        {
            return;
        }
        const node start = scroll_start();
        if( intent.scroll != glm::vec2( 0.0f ) )
        {
            m_scroll.by_amount( start, intent.scroll * ( m_settings.stick_scroll_speed * delta_time ) );
        }
        if( intent.pages != 0 )
        {
            m_scroll.by_page( start, static_cast<float>( intent.pages ) );
        }
    }

    node focus_navigator::scroll_start() const
    {
        for( node p = m_focus; p.valid() && m_doc.alive( p ); p = m_doc.parent( p ) )
        {
            if( m_scroll.scrollable( p ) )
            {
                return p;
            }
        }
        node largest;
        float largest_area = 0.0f;
        visit_displayed( [ & ]( node n ) {
            const glm::vec2 size = m_doc.bounds( n ).size();
            if( size.x * size.y > largest_area && m_scroll.scrollable( n ) && m_doc.visible( n ) )
            {
                largest = n;
                largest_area = size.x * size.y;
            }
        } );
        return largest;
    }
}
