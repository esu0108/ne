#include "ne/ui/menu_bar.h"

#include <algorithm>

namespace ne::ui
{
    using platform::key;
    using platform::mouse_button;

    namespace
    {
        bool is_access_key( key k ) noexcept
        {
            const u32 code = static_cast<u32>( k );
            return ( code >= 'A' && code <= 'Z' ) || ( code >= '0' && code <= '9' );
        }
    }

    menu_bar::menu_bar( ui_root& host, ui_layer layer, node parent, const menu_bar_style& style )
        : m_root( host ), m_layer( layer ), m_doc( host.document_of( layer ) ), m_input( host.interaction_of( layer ) ), m_style( style ),
          m_menu( host, style.menu )
    {
        m_doc.add_style_sheet( builtin_style(), style_layer::component );
        m_bar = m_doc.create( parent, "menu-bar" );
    }

    const style_sheet& menu_bar::builtin_style()
    {
        static const builtin_style_sheet builtin_sheet( R"nss(
                .menu-bar { flex-direction: row; align-items: stretch; align-self: stretch; gap: 2px; flex-shrink: 0; color: #e8e8ee; }
                .menu-bar-item { flex-direction: row; align-items: center; padding: 0 10px; margin: 4px 0; flex-shrink: 0; border-radius: 4px; }
                .menu-bar-item:selected { background: #ffffff1a; }
                .menu-bar-item.open { background: #ffffff2e; }
                .menu-bar-item:disabled { color: #e8e8ee55; }
                .menu-bar-label { font-size: 13px; white-space: nowrap; }
            )nss",
                                                  "<ui::menu_bar>" );
        return builtin_sheet.sheet;
    }

    menu_bar::~menu_bar()
    {
        close();
        m_menu.close();
        m_doc.destroy( m_bar );
    }

    void menu_bar::set_items( std::vector<menu_bar_item> entries )
    {
        if( entries == m_items )
        {
            return;
        }
        close();
        m_items = std::move( entries );
        build();
    }

    void menu_bar::build()
    {
        for( const item_nodes& n : m_nodes )
        {
            m_doc.destroy( n.box );
        }
        m_nodes.clear();
        for( const menu_bar_item& entry : m_items )
        {
            const node n = m_doc.create( m_bar, "menu-bar-item" );
            m_doc.set_state( n, state_bit::disabled, !entry.enabled );
            const node label = m_doc.create_text( n, parse_access_label( entry.label ).text );
            m_doc.set_classes( label, "menu-bar-label" );
            m_nodes.push_back( { .box = n, .label = label } );
        }
        m_shown_keys = false;
    }

    bool menu_bar::contains( glm::vec2 point ) const noexcept
    {
        return m_doc.bounds( m_bar ).contains( point ) || m_menu.contains( point );
    }

    void menu_bar::close()
    {
        m_menu.close();
        m_open = -1;
        leave_keyboard();
    }

    int menu_bar::item_at( glm::vec2 point ) const noexcept
    {
        for( std::size_t i = 0; i < m_nodes.size(); ++i )
        {
            if( m_doc.bounds( m_nodes[ i ].box ).contains( point ) )
            {
                return static_cast<int>( i );
            }
        }
        return -1;
    }

    int menu_bar::find_key( u32 k ) const noexcept
    {
        for( std::size_t i = 0; i < m_items.size(); ++i )
        {
            if( m_items[ i ].enabled && parse_access_label( m_items[ i ].label ).key == k )
            {
                return static_cast<int>( i );
            }
        }
        return -1;
    }

    int menu_bar::step( int from, int direction ) const noexcept
    {
        const int n = static_cast<int>( m_items.size() );
        for( int k = 1; k <= n; ++k )
        {
            const int i = ( ( from + direction * k ) % n + n ) % n;
            if( m_items[ static_cast<std::size_t>( i ) ].enabled )
            {
                return i;
            }
        }
        return -1;
    }

    void menu_bar::open_menu( int index, input_source source )
    {
        if( index < 0 || static_cast<std::size_t>( index ) >= m_items.size() || !m_items[ static_cast<std::size_t>( index ) ].enabled )
        {
            return;
        }
        const rect r = m_doc.bounds( m_nodes[ static_cast<std::size_t>( index ) ].box );
        m_open_by_keys = source != input_source::pointer || m_keyboard || m_alt_down;
        m_menu.set_show_access_keys( m_open_by_keys );
        m_menu.open( m_items[ static_cast<std::size_t>( index ) ].items, glm::vec2( r.min.x, r.max.y ), source, r );   // モーダルは context_menu が付ける
        m_open = index;
        m_hot = index;
        m_keyboard = false;
    }

    void menu_bar::enter_keyboard()
    {
        if( m_items.empty() )
        {
            return;
        }
        m_keyboard = true;
        if( m_hot < 0 || !m_items[ static_cast<std::size_t>( m_hot ) ].enabled )
        {
            m_hot = step( -1, 1 );
        }
    }

    void menu_bar::leave_keyboard()
    {
        m_keyboard = false;
        m_root.release_keyboard( m_layer );
    }

    void menu_bar::process()
    {
        m_selected.reset();
        if( !m_doc.alive( m_bar ) )
        {
            return;
        }
        const platform::input_state& input = m_root.raw_input();   // Alt・F10・Alt+文字はどの UI がキーボードを持っていても読む
        // キーで選んだ状態で、ほかの UI を押した(ui_root がキーボードを外した。押した操作はその UI に届いている)
        if( m_keyboard && !m_root.keyboard_captured( m_layer ) )
        {
            m_keyboard = false;
        }
        // 同じ UI の中の別の要素を押しても抜ける(メニューバーの項目なら下で開く)
        if( m_keyboard && std::any_of( input.pointer_events.begin(), input.pointer_events.end(), []( const platform::pointer_event& e ) { return e.down; } ) )
        {
            leave_keyboard();
        }

        const int was_index = follow_menu();
        handle_item_press( was_index );
        follow_hover( input );

        // ほかのポップアップ(右クリックのメニューなど)が開いている間は、キーを読まない
        if( m_root.popup_open() && !m_menu.is_open() )
        {
            m_alt_armed = false;
            m_alt_down = input.down( key::alt );
            refresh();
            return;
        }

        if( read_toggle( input ) )
        {
            if( m_menu.is_open() || m_keyboard )
            {
                close();
            }
            else
            {
                enter_keyboard();
            }
        }
        else if( !m_menu.is_open() )
        {
            handle_keys( input );
        }
        update_keyboard_capture();
        refresh();
    }

    // 開いているメニューの結果に従う(選んだ・閉じた・隣へ)。前のフレームに開いていた項目を返す(無ければ -1。
    // このフレームの初めに外を押して閉じたかもしれない)
    int menu_bar::follow_menu()
    {
        const int was_index = m_open;
        const bool was_open = was_index >= 0;
        m_menu.process();
        if( const auto chosen = m_menu.selected() )
        {
            m_selected = chosen;
            m_open = -1;
            leave_keyboard();
        }
        else if( was_open && !m_menu.is_open() )
        {
            // Esc で閉じたらメニューバーを選んだ状態に戻る。外を押して閉じたら抜ける
            m_open = -1;
            if( m_menu.dismissed() && !m_menu.dismissed_outside() )
            {
                enter_keyboard();
            }
            else
            {
                leave_keyboard();
            }
        }
        else if( m_menu.is_open() && m_menu.horizontal_request() != 0 )
        {
            open_menu( step( m_open, m_menu.horizontal_request() ), input_source::keyboard );   // 隣のメニュー(先頭を選ぶ)
        }
        return was_index;
    }

    // ポインタ: 項目を押すと開く(開いていた項目なら、外を押した扱いで閉じたまま)
    void menu_bar::handle_item_press( int was_index )
    {
        const bool was_open = was_index >= 0;
        for( const event& e : m_input.events() )
        {
            if( e.type != event_type::press || e.button != mouse_button::left )
            {
                continue;
            }
            for( std::size_t i = 0; i < m_nodes.size(); ++i )
            {
                if( !m_doc.within( e.target, m_nodes[ i ].box ) )
                {
                    continue;
                }
                const int index = static_cast<int>( i );
                if( was_open && was_index == index )
                {
                    m_menu.close();
                    m_open = -1;
                    leave_keyboard();
                }
                else
                {
                    m_keyboard = false;
                    open_menu( index, input_source::pointer );
                }
            }
        }
    }

    // 開いている間は、ほかの項目に乗るだけで替わる(ポインタはポップアップのレイヤーが持つので、生のカーソルで調べる)
    void menu_bar::follow_hover( const platform::input_state& input )
    {
        const bool moved = input.cursor != m_last_cursor;
        m_last_cursor = input.cursor;
        if( m_menu.is_open() && moved && input.cursor_inside )
        {
            const int under = item_at( input.cursor );
            if( under >= 0 && under != m_open && m_items[ static_cast<std::size_t>( under ) ].enabled )
            {
                open_menu( under, input_source::pointer );
            }
        }
    }

    // Alt だけを押して離したか、F10 を押した(選んだ状態に入る・抜ける)
    bool menu_bar::read_toggle( const platform::input_state& input )
    {
        const bool alt_down = input.down( key::alt );
        const bool alt_pressed = input.pressed( key::alt ) || ( alt_down && !m_alt_down );   // 1 フレームの中で押して離しても
        if( alt_pressed )
        {
            m_alt_armed = true;
        }
        for( const platform::text_event& e : input.text_events )
        {
            if( e.type == platform::text_event::kind::key && e.pressed_key != key::alt && e.pressed_key != key::shift && e.pressed_key != key::control )
            {
                m_alt_armed = false;   // Alt と一緒にほかのキーを押した
            }
        }
        if( !input.pointer_events.empty() )
        {
            m_alt_armed = false;
        }
        bool toggle = ( m_alt_down || alt_pressed ) && !alt_down && m_alt_armed;
        m_alt_down = alt_down;
        if( !alt_down )
        {
            m_alt_armed = false;
        }
        toggle |= input.pressed( key::f10 ) && !input.down( key::shift );
        return toggle;
    }

    // Alt+文字: その項目を開く。選んだ状態なら文字だけでも、矢印で選ぶ項目を替える(メニューが使ったキー(処理済み)は読まない)
    void menu_bar::handle_keys( const platform::input_state& input )
    {
        for( std::size_t i = 0; i < input.text_events.size(); ++i )
        {
            const platform::text_event& e = input.text_events[ i ];
            if( e.type != platform::text_event::kind::key || e.control || m_root.key_handled( i ) )
            {
                continue;
            }
            if( ( e.alt || m_keyboard ) && is_access_key( e.pressed_key ) )
            {
                if( const int index = find_key( static_cast<u32>( e.pressed_key ) ); index >= 0 )
                {
                    open_menu( index, input_source::keyboard );
                    break;
                }
                continue;
            }
            if( !m_keyboard )
            {
                continue;
            }
            switch( e.pressed_key )
            {
            case key::left:
            case key::right:
                m_hot = step( m_hot, e.pressed_key == key::right ? 1 : -1 );
                break;
            case key::down:
            case key::up:
            case key::enter:
            case key::space:
                open_menu( m_hot, input_source::keyboard );
                break;
            case key::escape:
                leave_keyboard();
                break;
            default:
                break;
            }
            if( m_menu.is_open() || !m_keyboard )
            {
                break;
            }
        }
    }

    // 選んだ状態の間はキーボードを取る(ほかの UI にキーを渡さない。ほかの UI を押すと ui_root が外す)
    void menu_bar::update_keyboard_capture()
    {
        if( m_keyboard && !m_menu.is_open() )
        {
            m_root.capture_keyboard( m_layer );
        }
        else
        {
            m_root.release_keyboard( m_layer );
        }
    }

    void menu_bar::refresh()
    {
        const bool keys = m_keyboard || m_alt_down || ( m_menu.is_open() && m_open_by_keys );
        if( keys != m_shown_keys )
        {
            m_shown_keys = keys;
            for( std::size_t i = 0; i < m_nodes.size(); ++i )
            {
                const access_label text = parse_access_label( m_items[ i ].label );
                if( keys && text.key != 0 )
                {
                    m_doc.set_rich_text( m_nodes[ i ].label, text.markup );
                }
                else
                {
                    m_doc.set_text( m_nodes[ i ].label, text.text );
                }
            }
        }
        for( std::size_t i = 0; i < m_nodes.size(); ++i )
        {
            const item_nodes& n = m_nodes[ i ];
            const int index = static_cast<int>( i );
            const bool open = m_menu.is_open() && m_open == index;
            const bool is_hot = ( m_keyboard && m_hot == index ) || ( !m_menu.is_open() && !m_keyboard && m_input.hovered( n.box ) && m_items[ i ].enabled );
            m_doc.toggle_class( n.box, "open", open );
            m_doc.set_state( n.box, state_bit::selected, is_hot && !open );
        }
    }
}
