#include "ne/ui/context_menu.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ne::ui
{
    using platform::gamepad_button;
    using platform::key;

    // --- 項目 ---

    menu_item menu_item::action( u32 item_id, std::string item_label, std::string item_shortcut, bool is_enabled )
    {
        return { .id = item_id, .label = std::move( item_label ), .shortcut = std::move( item_shortcut ), .enabled = is_enabled };
    }

    menu_item menu_item::check( u32 item_id, std::string item_label, bool is_checked, bool is_enabled )
    {
        return { .id = item_id, .label = std::move( item_label ), .enabled = is_enabled, .checked = is_checked };
    }

    menu_item menu_item::submenu( std::string item_label, std::vector<menu_item> child_items, bool is_enabled )
    {
        return { .label = std::move( item_label ), .enabled = is_enabled, .children = std::move( child_items ) };
    }

    menu_item menu_item::divider()
    {
        return { .enabled = false, .separator = true };
    }

    access_label parse_access_label( std::string_view label )
    {
        access_label out;
        const auto escape = []( std::string& to, char c ) {
            to += c;
            if( c == '<' )
            {
                to += '<';   // リッチテキストでは << が < そのもの
            }
        };
        for( std::size_t i = 0; i < label.size(); ++i )
        {
            const char c = label[ i ];
            if( c == '&' && i + 1 < label.size() )
            {
                const char next = label[ ++i ];
                if( next == '&' )
                {
                    out.text += '&';
                    out.markup += '&';
                    continue;
                }
                const bool is_ascii = ( next >= 'a' && next <= 'z' ) || ( next >= 'A' && next <= 'Z' ) || ( next >= '0' && next <= '9' );
                if( is_ascii && out.key == 0 )
                {
                    out.key = static_cast<u32>( next >= 'a' && next <= 'z' ? next - 'a' + 'A' : next );
                    out.text += next;
                    out.markup += "<u>";
                    escape( out.markup, next );
                    out.markup += "</u>";
                    continue;
                }
                out.text += next;   // 英数字でなければ & を捨てて字だけ
                escape( out.markup, next );
                continue;
            }
            out.text += c;
            escape( out.markup, c );
        }
        return out;
    }

    namespace
    {
        // 先頭の字(英数字なら大文字。それ以外は 0)
        u32 first_key( std::string_view text ) noexcept
        {
            if( text.empty() )
            {
                return 0;
            }
            const char c = text.front();
            if( c >= 'a' && c <= 'z' )
            {
                return static_cast<u32>( c - 'a' + 'A' );
            }
            return ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) ? static_cast<u32>( c ) : 0u;
        }

        // 点が三角形 a b c の中(縁を含む)
        bool inside_triangle( glm::vec2 p, glm::vec2 a, glm::vec2 b, glm::vec2 c ) noexcept
        {
            const auto cross = []( glm::vec2 o, glm::vec2 u, glm::vec2 v ) { return ( u.x - o.x ) * ( v.y - o.y ) - ( u.y - o.y ) * ( v.x - o.x ); };
            const float d1 = cross( a, b, p );
            const float d2 = cross( b, c, p );
            const float d3 = cross( c, a, p );
            const bool negative = d1 < 0.0f || d2 < 0.0f || d3 < 0.0f;
            const bool positive = d1 > 0.0f || d2 > 0.0f || d3 > 0.0f;
            return !( negative && positive );
        }
    }

    // --- 開く・閉じる ---

    context_menu::context_menu( ui_root& root, const context_menu_style& style )
        : m_root( root ), m_doc( root.popup_document() ), m_input( root.popup_interaction() ), m_style( style )
    {
        m_root.add_popup( *this );
        m_doc.add_style_sheet( builtin_style(), style_layer::component );
        m_doc.add_component( *this );
    }

    const style_sheet& context_menu::builtin_style()
    {
        static const builtin_style_sheet builtin_sheet( R"nss(
                .menu { flex-direction: column; align-items: stretch; padding: 4px; min-width: 180px; overflow: scroll;
                        background: #232737f8; border: 1px #ffffff26; border-radius: 8px; box-shadow: 0 6px 18px #00000080; color: #e8e8ee; }
                .menu-item { flex-direction: row; align-items: center; height: 26px; flex-shrink: 0; padding: 0 10px 0 5px; border-radius: 5px; }
                .menu-item:selected { background: #7f5af0a8; }
                .menu-item:disabled { color: #e8e8ee55; }
                .menu-separator { height: 1px; margin: 4px 5px; flex-shrink: 0; background: #ffffff1c; }
                .menu-mark { width: 18px; height: 26px; flex-shrink: 0; }
                .menu-label { flex-grow: 1; font-size: 13px; white-space: nowrap; }
                .menu-shortcut { margin-left: 28px; flex-shrink: 0; font-size: 13px; white-space: nowrap; color: #e8e8ee8c; }
                .menu-arrow { width: 12px; height: 26px; margin-left: 4px; flex-shrink: 0; color: #e8e8ee8c; }
                .menu-item:disabled .menu-shortcut, .menu-item:disabled .menu-arrow { color: #e8e8ee55; }
            )nss",
                                                  "<ui::context_menu>" );
        return builtin_sheet.sheet;
    }

    context_menu::~context_menu()
    {
        close();
        m_doc.remove_component( *this );
        m_root.remove_popup( *this );
    }

    void context_menu::popup_dismiss()
    {
        close();
        m_dismiss_pending = true;
    }

    node context_menu::row( std::size_t level, std::size_t index ) const noexcept
    {
        if( level >= m_panels.size() || index >= m_panels[ level ].rows.size() )
        {
            return {};
        }
        return m_panels[ level ].rows[ index ];
    }

    void context_menu::open( std::vector<menu_item> items, glm::vec2 position, input_source source, const rect& avoid )
    {
        close();
        m_avoid = avoid;
        m_access_keys_shown = m_show_access_keys || source != input_source::pointer;
        if( items.empty() )
        {
            return;
        }
        m_items = std::move( items );
        // すべての上に出すコンテナ(大きさ 0。当たり判定は中のパネルだけ)
        layout_style layer_style;
        layer_style.position = position::absolute;
        layer_style.width = length::px( 0.0f );
        layer_style.height = length::px( 0.0f );
        visual_style look;
        look.hit_testable = false;
        m_layer = m_doc.create( m_doc.root(), "menu-layer", layer_style, look );

        m_keyboard = source != input_source::pointer;
        panel_state& p = m_panels.emplace_back();
        p.items = &m_items;
        p.anchor = position;
        build( p );
        if( m_keyboard )
        {
            set_active( 0, first_selectable( p ) );
        }
        m_hover = {};
        m_pending = {};
        m_pad_held = 0;
        m_last_cursor = glm::vec2( -1e9f );
    }

    void context_menu::close()
    {
        if( m_layer.valid() )
        {
            m_doc.destroy( m_layer );
        }
        m_layer = {};
        m_panels.clear();
        m_items.clear();
        m_hover = {};
        m_pending = {};
        m_avoid = {};
    }

    void context_menu::set_active_item( u32 item_id )
    {
        const auto it = std::ranges::find_if( m_items, [ & ]( const menu_item& item ) { return item.selectable() && item.id == item_id; } );
        if( is_open() && it != m_items.end() )
        {
            m_keyboard = true;
            set_active( 0, static_cast<int>( it - m_items.begin() ) );
        }
    }

    void context_menu::set_items( std::vector<menu_item> items )
    {
        if( !is_open() || items == m_items )
        {
            return;
        }
        if( items.empty() )
        {
            close();
            return;
        }
        const glm::vec2 anchor = m_panels.front().anchor;
        const int is_active = m_panels.front().active;
        close_from( 0 );
        m_items = std::move( items );
        panel_state& p = m_panels.emplace_back();
        p.items = &m_items;
        p.anchor = anchor;
        p.age = m_style.open_time;   // 開く演出はやり直さない
        build( p );
        if( is_active >= 0 && static_cast<std::size_t>( is_active ) < m_items.size() && m_items[ static_cast<std::size_t>( is_active ) ].selectable() )
        {
            set_active( 0, is_active );
        }
    }

    void context_menu::close_from( std::size_t level )
    {
        while( m_panels.size() > level )
        {
            m_doc.destroy( m_panels.back().box );
            m_panels.pop_back();
        }
    }

    // パネルと行の要素を作る(見た目はスタイルシートのクラスと状態。直接書くのは位置・高さの上限・開く演出・スクロールバー)
    void context_menu::build( panel_state& p )
    {
        const float scale = std::max( m_doc.scale(), 1e-6f );
        const float viewport_height = m_doc.bounds( m_doc.root() ).height() / scale;

        layout_style box;
        box.position = position::absolute;
        if( viewport_height > 0.0f )
        {
            box.max_height = length::px( std::max( viewport_height - m_style.edge_margin * 2.0f, 40.0f ) );
        }
        box.inset = { p.anchor.x / scale, p.anchor.y / scale, 0.0f, 0.0f };
        visual_style look;
        look.visible = false;   // 置くまで見せない(after_layout)
        look.transform_origin = glm::vec2( 0.0f );
        look.scrollbar.width = 4.0f;
        look.scrollbar.hover_width = 8.0f;
        p.box = m_doc.create( m_layer, "menu", box, look );

        p.rows.clear();
        for( const menu_item& item : *p.items )
        {
            if( item.separator )
            {
                visual_style v;
                v.hit_testable = false;   // 区切り線の上はパネル
                p.rows.push_back( m_doc.create( p.box, "menu-separator", {}, v ) );
                continue;
            }
            const node r = m_doc.create( p.box, item.has_submenu() ? "menu-item submenu" : "menu-item" );
            m_doc.set_state( r, state_bit::disabled, !item.enabled );
            m_doc.set_state( r, state_bit::checked, item.checked );

            // 左のマークの列(チェック。文字の色で描く)
            const node mark = m_doc.create_canvas(
                r,
                [ checked = item.checked ]( draw_list& list, const canvas_context& c ) {
                    if( !checked )
                    {
                        return;
                    }
                    const glm::vec2 m = ( c.content.min + c.content.max ) * 0.5f;
                    const float k = 4.0f * c.scale;
                    const glm::vec2 points[] = { m + glm::vec2( -k, 0.0f ), m + glm::vec2( -k * 0.3f, k * 0.7f ), m + glm::vec2( k, -k * 0.8f ) };
                    list.add_polyline( points, { .stroke = c.text_color.with_alpha( c.opacity ), .width = 1.6f * c.scale,
                                                 .cap = line_cap::round } );
                } );
            m_doc.set_classes( mark, "menu-mark" );

            const access_label text = parse_access_label( item.label );
            const node label = m_access_keys_shown && text.key != 0 ? m_doc.create_rich_text( r, text.markup ) : m_doc.create_text( r, text.text );
            m_doc.set_classes( label, "menu-label" );

            if( !item.shortcut.empty() )
            {
                m_doc.set_classes( m_doc.create_text( r, item.shortcut ), "menu-shortcut" );
            }

            // 子のメニューのマーク(▸)。無くても場所は取る(ショートカットの列を揃える)
            const node arrow = m_doc.create_canvas( r, [ has = item.has_submenu() ]( draw_list& list, const canvas_context& c ) {
                if( !has )
                {
                    return;
                }
                const glm::vec2 m = ( c.content.min + c.content.max ) * 0.5f;
                const float k = 3.5f * c.scale;
                const glm::vec2 points[] = { m + glm::vec2( -k * 0.5f, -k ), m + glm::vec2( k * 0.5f, 0.0f ), m + glm::vec2( -k * 0.5f, k ) };
                list.add_polyline( points, { .stroke = c.text_color.with_alpha( c.opacity ), .width = 1.5f * c.scale,
                                             .cap = line_cap::round } );
            } );
            m_doc.set_classes( arrow, "menu-arrow" );
            p.rows.push_back( r );
        }
        p.placed = false;
    }

    void context_menu::set_active( std::size_t level, int index )
    {
        if( level >= m_panels.size() )
        {
            return;
        }
        panel_state& p = m_panels[ level ];
        if( index >= 0 && ( static_cast<std::size_t>( index ) >= p.items->size() || !( *p.items )[ static_cast<std::size_t>( index ) ].selectable() ) )
        {
            index = -1;
        }
        if( p.active == index )
        {
            return;
        }
        if( p.active >= 0 )
        {
            m_doc.set_state( p.rows[ static_cast<std::size_t>( p.active ) ], state_bit::selected, false );
        }
        p.active = index;
        if( index >= 0 )
        {
            m_doc.set_state( p.rows[ static_cast<std::size_t>( index ) ], state_bit::selected, true );
            p.reveal_active = m_keyboard;
        }
    }

    int context_menu::first_selectable( const panel_state& p, bool last ) const noexcept
    {
        const int n = static_cast<int>( p.items->size() );
        for( int k = 0; k < n; ++k )
        {
            const int i = last ? n - 1 - k : k;
            if( ( *p.items )[ static_cast<std::size_t>( i ) ].selectable() )
            {
                return i;
            }
        }
        return -1;
    }

    void context_menu::move_active( std::size_t level, int step )
    {
        panel_state& p = m_panels[ level ];
        const int n = static_cast<int>( p.items->size() );
        if( p.active < 0 )
        {
            set_active( level, first_selectable( p, step < 0 ) );
            return;
        }
        for( int k = 1; k <= n; ++k )
        {
            const int i = ( ( p.active + step * k ) % n + n ) % n;   // 端で回る
            if( ( *p.items )[ static_cast<std::size_t>( i ) ].selectable() )
            {
                set_active( level, i );
                return;
            }
        }
    }

    void context_menu::jump_active( std::size_t level, bool last )
    {
        set_active( level, first_selectable( m_panels[ level ], last ) );
    }

    void context_menu::open_submenu( std::size_t level, int index, bool keyboard )
    {
        const menu_item& item = ( *m_panels[ level ].items )[ static_cast<std::size_t>( index ) ];
        if( !item.has_submenu() || !item.enabled )
        {
            return;
        }
        set_active( level, index );
        if( level + 1 < m_panels.size() && m_panels[ level + 1 ].owner == index )
        {
            close_from( level + 2 );   // もう開いている
        }
        else
        {
            close_from( level + 1 );
            panel_state& p = m_panels.emplace_back();
            p.items = &item.children;
            p.owner = index;
            build( p );
        }
        if( keyboard )
        {
            set_active( level + 1, first_selectable( m_panels[ level + 1 ] ) );
        }
        m_pending = {};
    }

    void context_menu::select( const menu_item& item )
    {
        m_selected = item.id;
        close();
    }

    void context_menu::activate( std::size_t level, int index, bool keyboard )
    {
        if( level >= m_panels.size() || index < 0 || static_cast<std::size_t>( index ) >= m_panels[ level ].items->size() )
        {
            return;
        }
        const menu_item& item = ( *m_panels[ level ].items )[ static_cast<std::size_t>( index ) ];
        if( !item.selectable() )
        {
            return;
        }
        if( item.has_submenu() )
        {
            open_submenu( level, index, keyboard );
            return;
        }
        select( item );
    }

    context_menu::location context_menu::locate( node n ) const noexcept
    {
        for( node p = n; p.valid(); p = m_doc.parent( p ) )
        {
            for( std::size_t level = 0; level < m_panels.size(); ++level )
            {
                const panel_state& panel_info = m_panels[ level ];
                if( p == panel_info.box )
                {
                    return { static_cast<int>( level ), -1 };
                }
                const auto it = std::find( panel_info.rows.begin(), panel_info.rows.end(), p );
                if( it != panel_info.rows.end() )
                {
                    return { static_cast<int>( level ), static_cast<int>( it - panel_info.rows.begin() ) };
                }
            }
        }
        return {};
    }

    // 安全な三角形: 前のフレームのカーソル(from)と、子のメニューの近い辺の2つの角でできる三角形の中を進んでいる
    bool context_menu::heading_to( std::size_t level, glm::vec2 from, glm::vec2 to ) const noexcept
    {
        if( level >= m_panels.size() || from == to || from.x < -1e8f )
        {
            return false;
        }
        const rect box = m_doc.bounds( m_panels[ level ].box );
        const float edge = m_panels[ level ].flip_x ? box.max.x : box.min.x;
        const float slack = 2.0f * m_doc.scale();   // 縁の上で少し外れても続ける
        const glm::vec2 top( edge, box.min.y - slack );
        const glm::vec2 bottom( edge, box.max.y + slack );
        return inside_triangle( to, from, top, bottom );
    }

    // --- 1 フレーム ---

    void context_menu::process()
    {
        m_selected.reset();
        m_dismissed = std::exchange( m_dismiss_pending, false );   // このフレームの初めに ui_root が閉じた(外を押した)
        m_outside = m_dismissed;
        m_horizontal = 0;
        if( !is_open() )
        {
            return;
        }
        if( !m_doc.alive( m_layer ) )
        {
            m_layer = {};
            m_panels.clear();
            m_items.clear();
            return;
        }
        const platform::input_state& input = m_root.input( m_root.popup_layer() );
        const float delta_time = std::max( m_root.delta_time(), 0.0f );
        advance_animations( delta_time );
        if( !handle_releases() )
        {
            return;
        }
        handle_pointer( input.cursor, delta_time );
        if( !handle_keys( input ) )
        {
            return;
        }
        handle_gamepads( m_root.gamepads( m_root.popup_layer() ), delta_time );
    }

    void context_menu::advance_animations( float delta_time )
    {
        for( panel_state& p : m_panels )
        {
            if( p.placed && p.age < m_style.open_time )
            {
                p.age += delta_time;
                apply_animation( p );
            }
        }
    }

    // 行の上で離したら決める(左・右のどちらでも。外を押したら ui_root が閉じている)。閉じたら false
    bool context_menu::handle_releases()
    {
        for( const event& e : m_input.events() )
        {
            if( e.type == event_type::release && e.source == input_source::pointer && e.button != platform::mouse_button::middle )
            {
                const location at = locate( e.target );
                if( at.row >= 0 )
                {
                    m_keyboard = false;
                    activate( static_cast<std::size_t>( at.level ), at.row, false );
                    if( !is_open() )
                    {
                        return false;
                    }
                }
            }
        }
        return true;
    }

    // キー(押し続けたときの繰り返しも text_events に入る)。閉じたら false
    bool context_menu::handle_keys( const platform::input_state& input )
    {
        for( std::size_t i = 0; i < input.text_events.size(); ++i )
        {
            const platform::text_event& e = input.text_events[ i ];
            if( e.type == platform::text_event::kind::key )
            {
                m_root.handle_key( i );   // 開いている間のキーはメニューのもの(メニューバーなどが同じキーを読まない)
                handle_key( e.pressed_key );
                if( !is_open() )
                {
                    return false;
                }
            }
        }
        return true;
    }

    // ゲームパッド: 十字キー・左スティック(繰り返す)、A で決める、B で戻る
    void context_menu::handle_gamepads( std::span<const platform::gamepad_state> gamepads, float delta_time )
    {
        int held = 0;
        bool accept = false;
        bool back = false;
        for( const platform::gamepad_state& pad : gamepads )
        {
            if( !pad.connected )
            {
                continue;
            }
            if( held == 0 )
            {
                held = pad.down( gamepad_button::dpad_up )      ? 1
                       : pad.down( gamepad_button::dpad_down )  ? 2
                       : pad.down( gamepad_button::dpad_left )  ? 3
                       : pad.down( gamepad_button::dpad_right ) ? 4
                                                                : 0;
            }
            if( held == 0 && glm::length( pad.left_stick ) >= m_input.settings().stick_threshold )
            {
                const glm::vec2 stick = pad.left_stick;   // 左スティックの倒し具合(上が正)
                held = std::abs( stick.y ) >= std::abs( stick.x ) ? ( stick.y > 0.0f ? 1 : 2 ) : ( stick.x < 0.0f ? 3 : 4 );
            }
            accept |= pad.pressed( gamepad_button::a );
            back |= pad.pressed( gamepad_button::b );
        }
        int steps = 0;
        if( held != m_pad_held )
        {
            m_pad_held = held;
            m_pad_repeat.start( m_style.repeat_delay );
            steps = held != 0 ? 1 : 0;
        }
        else if( held != 0 )
        {
            steps = static_cast<int>( m_pad_repeat.advance( delta_time, m_style.repeat_interval ) );
        }
        constexpr key pad_keys[] = { key::up, key::up, key::down, key::left, key::right };
        for( int k = 0; k < steps && is_open(); ++k )
        {
            handle_key( pad_keys[ held ] );
        }
        if( accept && is_open() )
        {
            handle_key( key::enter );
        }
        if( back && is_open() )
        {
            handle_key( key::escape );
        }
    }

    void context_menu::handle_pointer( glm::vec2 cursor, float delta_time )
    {
        const location at = locate( m_input.hover_target() );
        if( m_last_cursor.x < -1e8f )
        {
            m_last_cursor = cursor;   // 開いた後の初めてのフレーム(キーで開いたなら、止まったカーソルで選び直さない)
        }
        const bool moved = cursor != m_last_cursor;
        const glm::vec2 from = m_last_cursor;
        m_last_cursor = cursor;
        if( moved )
        {
            m_keyboard = false;
        }
        if( m_keyboard )
        {
            return;   // キーで動かしている間は、止まったカーソルの下の行で選び直さない
        }
        if( at.level < 0 )
        {
            leave_panels( at, moved );
            return;
        }

        const std::size_t level = static_cast<std::size_t>( at.level );
        // 奥のパネルの上にいるなら、手前のパネルは所有者の行を強調したまま、切り替えを待たない
        for( std::size_t k = 0; k + 1 < m_panels.size() && k < level; ++k )
        {
            set_active( k, m_panels[ k + 1 ].owner );
        }
        if( m_pending.level >= 0 && m_pending.level < at.level )
        {
            m_pending = {};
        }
        if( at.row < 0 )
        {
            m_hover = at;
            return;   // パネルの余白・区切り線
        }
        hover_row( at, moved, from, cursor, delta_time );
    }

    // メニューの外: 子のメニューを持たない一番奥のパネルの強調を消す。待っている切り替えもやめる
    void context_menu::leave_panels( location at, bool moved )
    {
        if( moved )
        {
            const std::size_t last = m_panels.size() - 1;
            const panel_state& p = m_panels[ last ];
            if( p.active >= 0 && !( *p.items )[ static_cast<std::size_t>( p.active ) ].has_submenu() )
            {
                set_active( last, -1 );
            }
            m_pending = {};
        }
        m_hover = at;
    }

    // 行の上: 強調を移し、待つ時間が過ぎたら子のメニューを閉じる・開く
    void context_menu::hover_row( location at, bool moved, glm::vec2 from, glm::vec2 cursor, float delta_time )
    {
        const std::size_t level = static_cast<std::size_t>( at.level );
        const bool child_open = level + 1 < m_panels.size();
        const int child_owner = child_open ? m_panels[ level + 1 ].owner : -1;
        const bool changed = at.level != m_hover.level || at.row != m_hover.row;
        m_hover = at;

        if( child_open && child_owner == at.row )
        {
            // 開いている子のメニューの所有者: 奥のパネルを閉じて、そのまま
            set_active( level, at.row );
            close_from( level + 2 );
            m_pending = {};
            return;
        }
        if( child_open && !wait_to_close_child( at, changed, moved && heading_to( level + 1, from, cursor ), delta_time ) )
        {
            return;
        }
        set_active( level, at.row );
        const menu_item& item = ( *m_panels[ level ].items )[ static_cast<std::size_t>( at.row ) ];
        if( !item.has_submenu() || !item.enabled )
        {
            m_pending = {};
            return;
        }
        // 子のメニューを開くのは、submenu_delay 秒乗ってから(押せばすぐ)
        if( m_pending.level != at.level || m_pending.row != at.row || ( changed && !child_open ) )
        {
            m_pending = at;
            m_pending_time = 0.0f;
        }
        else
        {
            m_pending_time += delta_time;
        }
        if( m_pending_time >= m_style.submenu_delay )
        {
            m_pending = {};
            open_submenu( level, at.row, false );
        }
    }

    // 別の行の上で子のメニューが開いている: 待つ時間が過ぎたら閉じて true(待つ時間はそのまま続け、この行の子のメニューを開くのに使う)
    bool context_menu::wait_to_close_child( location at, bool changed, bool heading_to_child, float delta_time )
    {
        const std::size_t level = static_cast<std::size_t>( at.level );
        if( heading_to_child )
        {
            // 子のメニューへ斜めに動かしている間は、途中の行で切り替えない(安全な三角形。待つ時間も進めない)
            m_pending = at;
            m_pending_time = 0.0f;
            return false;
        }
        // 強調はすぐ移し、子のメニューは submenu_close_delay 秒だけ開いたままにする(戻れば閉じない)
        set_active( level, at.row );
        if( m_pending.level == at.level && m_pending.row == at.row && !changed )
        {
            m_pending_time += delta_time;
        }
        else
        {
            m_pending = at;
            m_pending_time = 0.0f;
        }
        if( m_pending_time < m_style.submenu_close_delay )
        {
            return false;
        }
        close_from( level + 1 );
        return true;
    }

    void context_menu::handle_key( key k )
    {
        const std::size_t level = m_panels.size() - 1;   // 一番奥のパネル
        switch( k )
        {
        case key::up:
        case key::down:
            m_keyboard = true;
            move_active( level, k == key::down ? 1 : -1 );
            break;
        case key::home:
        case key::end:
            m_keyboard = true;
            jump_active( level, k == key::end );
            break;
        case key::right:
        {
            m_keyboard = true;
            const panel_state& p = m_panels[ level ];
            if( p.active >= 0 && ( *p.items )[ static_cast<std::size_t>( p.active ) ].has_submenu() &&
                ( *p.items )[ static_cast<std::size_t>( p.active ) ].enabled )
            {
                open_submenu( level, p.active, true );
            }
            else
            {
                m_horizontal = 1;   // メニューバーなら右のメニューへ
            }
            break;
        }
        case key::left:
            m_keyboard = true;
            if( level > 0 )
            {
                close_from( level );
            }
            else
            {
                m_horizontal = -1;   // メニューバーなら左のメニューへ
            }
            break;
        case key::enter:
        case key::space:
        {
            m_keyboard = true;
            const panel_state& p = m_panels[ level ];
            if( p.active >= 0 )
            {
                activate( level, p.active, true );
            }
            break;
        }
        case key::escape:
            if( level > 0 )
            {
                close_from( level );
                m_keyboard = true;
            }
            else
            {
                close();
                m_dismissed = true;
            }
            break;
        default:
        {
            const u32 code = static_cast<u32>( k );
            if( ( code >= 'A' && code <= 'Z' ) || ( code >= '0' && code <= '9' ) )
            {
                handle_access_key( level, code );
            }
            break;
        }
        }
    }

    // 文字キー: アクセスキーの項目を決める(同じ字が2つ以上なら順に選ぶ)。無ければ先頭の字が同じ項目を順に選ぶ
    void context_menu::handle_access_key( std::size_t level, u32 key )
    {
        const panel_state& p = m_panels[ level ];
        const int n = static_cast<int>( p.items->size() );
        std::vector<int> access;
        std::vector<int> first;
        for( int i = 0; i < n; ++i )
        {
            const menu_item& item = ( *p.items )[ static_cast<std::size_t>( i ) ];
            if( !item.selectable() )
            {
                continue;
            }
            const access_label text = parse_access_label( item.label );
            if( text.key == key )
            {
                access.push_back( i );
            }
            else if( text.key == 0 && first_key( text.text ) == key )
            {
                first.push_back( i );
            }
        }
        m_keyboard = true;
        if( access.size() == 1 )
        {
            set_active( level, access.front() );
            activate( level, access.front(), true );
            return;
        }
        const std::vector<int>& candidates = access.empty() ? first : access;
        if( candidates.empty() )
        {
            return;
        }
        // 今の項目の次から
        const auto next = std::find_if( candidates.begin(), candidates.end(), [ & ]( int i ) { return i > p.active; } );
        set_active( level, next != candidates.end() ? *next : candidates.front() );
    }

    // --- 置き方 ---

    void context_menu::apply_animation( panel_state& p )
    {
        float opacity = 1.0f;
        float scale = 1.0f;
        if( p.placed && m_style.open_time > 0.0f && p.age < m_style.open_time )
        {
            const float t = std::clamp( p.age / m_style.open_time, 0.0f, 1.0f );
            const float e = 1.0f - ( 1.0f - t ) * ( 1.0f - t ) * ( 1.0f - t );   // ease-out
            opacity = e;
            scale = 0.96f + 0.04f * e;
        }
        visual_style& v = m_doc.edit_visual( p.box );
        v.visible = p.placed ? std::nullopt : std::optional( false );
        v.opacity = opacity;
        v.transform.scale = glm::vec2( scale );
        v.transform_origin = glm::vec2( p.flip_x ? 1.0f : 0.0f, p.flip_y ? 1.0f : 0.0f );
    }

    bool context_menu::after_layout()
    {
        if( !is_open() || !m_doc.alive( m_layer ) )
        {
            return false;
        }
        const float scale = std::max( m_doc.scale(), 1e-6f );
        const rect view = m_doc.bounds( m_doc.root() );
        const glm::vec2 origin = m_doc.bounds( m_layer ).min;
        const float margin = m_style.edge_margin * scale;
        bool moved = false;
        for( std::size_t level = 0; level < m_panels.size(); ++level )
        {
            panel_state& p = m_panels[ level ];
            // 縦にずらせる(画面に入りきらない)なら、スクロールバーの分を右に空ける(選んだ行の背景を重ねない)。並べ直してから置く
            if( !m_doc.layout( p.box ).scrollbar_gutter && m_doc.scroll_range( p.box ).y > 0.0f )
            {
                m_doc.edit_layout( p.box ).scrollbar_gutter = true;
                moved = true;
                continue;
            }
            const glm::vec2 size = m_doc.bounds( p.box ).size();
            glm::vec2 at( 0.0f );
            // 収まる向きを選び、それでも出るなら画面の中へずらす
            const auto fit = [ & ]( float wanted, float flipped, float length, int axis, bool& flip ) {
                const popup_axis placed = fit_popup_axis( wanted, flipped, length, view.min[ axis ], view.max[ axis ], margin );
                flip = placed.flipped;
                return placed.position;
            };
            if( level == 0 )
            {
                // avoid があれば、反対側はその四角の右端・上端に合わせる(メニューバーの項目の上に出す)
                const bool avoiding = !m_avoid.empty();
                at.x = fit( p.anchor.x, ( avoiding ? m_avoid.max.x : p.anchor.x ) - size.x, size.x, 0, p.flip_x );
                at.y = fit( p.anchor.y, ( avoiding ? m_avoid.min.y : p.anchor.y ) - size.y, size.y, 1, p.flip_y );
            }
            else
            {
                const panel_state& parent = m_panels[ level - 1 ];
                const rect pb = m_doc.bounds( parent.box );
                const rect owner = m_doc.bounds( parent.rows[ static_cast<std::size_t>( p.owner ) ] );
                const float overlap = 2.0f * scale;
                // 親と同じ向きを先に試す(親が左へ出ているなら左)。どちらにも入らなければ先に試した向きのまま画面の中へずらす
                const float right = pb.max.x - overlap;
                const float left = pb.min.x - size.x + overlap;
                const bool right_fits = right + size.x <= view.max.x - margin;
                const bool left_fits = left >= view.min.x + margin;
                p.flip_x = parent.flip_x ? ( left_fits || !right_fits ) : ( !right_fits && left_fits );
                at.x = std::max( std::min( p.flip_x ? left : right, view.max.x - margin - size.x ), view.min.x + margin );
                bool unused = false;
                // 行の上端に子の先頭の行を揃える(パネルの上端から先頭の行までの枠線と余白の分だけ上へ)
                const float lead = p.rows.empty() ? 0.0f : m_doc.bounds( p.rows.front() ).min.y - m_doc.bounds( p.box ).min.y;
                const float top = owner.min.y - lead;
                at.y = fit( top, top, size.y, 1, unused );
            }
            const glm::vec2 inset = ( at - origin ) / scale;
            if( glm::any( glm::greaterThan( glm::abs( inset - p.placed_at ), glm::vec2( 0.01f ) ) ) )
            {
                layout_style& l = m_doc.edit_layout( p.box );
                l.inset = { inset.x, inset.y, 0.0f, 0.0f };
                p.placed_at = inset;
                moved = true;
            }
            if( !p.placed )
            {
                p.placed = true;
                apply_animation( p );
                moved = true;   // 見えるようにする(スタイルを計算し直す)
            }
            if( std::exchange( p.reveal_active, false ) && p.active >= 0 )
            {
                const rect chosen = m_doc.bounds( p.rows[ static_cast<std::size_t>( p.active ) ] );
                const rect panel_view = m_doc.content_bounds( p.box );
                const float over = std::max( chosen.max.y - panel_view.max.y, 0.0f ) + std::min( chosen.min.y - panel_view.min.y, 0.0f );
                if( over != 0.0f )
                {
                    m_doc.set_scroll( p.box, m_doc.scroll( p.box ) + glm::vec2( 0.0f, over / scale ) );
                }
            }
        }
        return moved;
    }

    bool context_menu::contains( glm::vec2 point ) const noexcept
    {
        return std::any_of( m_panels.begin(), m_panels.end(), [ & ]( const panel_state& p ) {
            const rect r = m_doc.bounds( p.box );
            return p.placed && r.contains( point );
        } );
    }

    bool context_menu::animating() const noexcept
    {
        return std::any_of( m_panels.begin(), m_panels.end(), [ & ]( const panel_state& p ) { return !p.placed || p.age < m_style.open_time; } );
    }
}
