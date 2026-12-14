// ui::immediate: 作成、1 フレーム、ID とコンテナ、並べ方、ウィンドウ

#include "ui/immediate_parts.h"

#include "ne/core/log.h"
#include "ne/ui/text_field.h"

#include <algorithm>

namespace ne::ui
{
    namespace
    {
        // 組み込みのスタイルシート(デバッグ用の見た目)
        constexpr std::string_view builtin_text = R"nss(
            $panel: #1c1f2bf0;
            $titlebar: #272c3c;
            $frame: #ffffff12;
            $frame-hover: #ffffff22;
            $frame-active: #ffffff30;
            $accent: #7f5af0;
            $text: #e8e8ee;
            $muted: #e8e8ee99;

            .window { background: $panel; border: 1px #ffffff1c; border-radius: 8px; box-shadow: 0 6px 20px #00000070; color: $text; }
            .window-title { background: $titlebar; border-radius: 7px 7px 0 0; padding: 5px 8px; gap: 6px; }
            .window.collapsed .window-title { border-radius: 7px; }
            .window-title .t { font-size: 13px; font-weight: 600; }
            .window-close { border-radius: 4px; cursor: pointer; }
            .window-close:hover { background: $frame-hover; }
            .window-content { padding: 8px 10px; gap: 6px; }
            .window.docked { border: 0px #00000000; border-radius: 0; box-shadow: none; }

            .t { font-size: 12px; white-space: nowrap; }
            .text { white-space: normal; }
            .muted { color: $muted; }
            .field { gap: 12px; }

            .button { padding: 4px 12px; background: $frame; border-radius: 4px; cursor: pointer; transition: background 0.08s ease-out; }
            .button:hover { background: $frame-hover; }
            .button:pressed { background: $accent; transition: none; }

            .checkbox { gap: 6px; cursor: pointer; }
            .check-box { background: $frame; border-radius: 3px; transition: background 0.08s ease-out; }
            .checkbox:hover .check-box { background: $frame-hover; }
            .checkbox:checked .check-box { background: $accent; }

            .slider { gap: 8px; }
            .slider-track { background: $frame; border-radius: 4px; cursor: pointer; }
            .slider-track:hover { background: $frame-hover; }
            .slider-fill { background: #7f5af0b0; border-radius: 4px; }
            .slider-input { background: #10121a; border: 1px $accent; border-radius: 4px; padding: 0 6px; }

            .separator { background: #ffffff1c; }

            .header { background: $frame; border-radius: 4px; padding: 4px 6px; gap: 6px; cursor: pointer; }
            .header:hover { background: $frame-hover; }
            .tree-row { padding: 2px 4px; gap: 4px; border-radius: 4px; cursor: pointer; }
            .tree-row:hover { background: $frame-hover; }
            .tree-row:selected { background: #7f5af060; }
            .tree-children { padding: 0 0 0 14px; }

            .plot-frame { background: #00000040; border-radius: 4px; }
            .progress { background: $frame; border-radius: 4px; }
            .progress-fill { background: #7f5af0c0; border-radius: 4px; }
            .input { gap: 8px; }
            .input-box { background: #10121a; border: 1px #ffffff22; border-radius: 4px; padding: 0 6px; }
            .input-box:focus { border-color: $accent; }
            .combo { gap: 8px; }
            .combo-box { background: $frame; border-radius: 4px; padding: 0 8px; gap: 6px; cursor: pointer; }
            .combo-box:hover { background: $frame-hover; }
            .popup { background: #232737f8; border: 1px #ffffff26; border-radius: 6px; padding: 4px; box-shadow: 0 6px 16px #00000080; color: $text; }
            .popup-item { padding: 3px 8px; border-radius: 4px; cursor: pointer; }
            .popup-item:hover { background: $frame-hover; }
            .popup-item:selected { background: #7f5af060; }
            .table-row { padding: 2px 6px; gap: 8px; }
            .table-row.odd { background: #ffffff08; }
            .table-row.header { background: $frame; border-radius: 4px; }
            .table-row.header .t { color: $muted; }
            .swatch { gap: 8px; }
            .swatch-box { border: 1px #ffffff30; border-radius: 3px; }
        )nss";
    }

    const style_sheet& detail::immediate_style()
    {
        static const builtin_style_sheet builtin_sheet( builtin_text, "<ui::immediate>" );
        return builtin_sheet.sheet;
    }

    immediate::immediate( text_system& text_engine, const immediate_settings& settings )
        : m_doc( text_engine ), m_ui( m_doc, settings.input ), m_settings( settings )
    {
        m_doc.add_style_sheet( detail::immediate_style(), style_layer::component );
        m_doc.add_style_sheet( m_sheet, style_layer::application );   // style() の規則(組み込みの規則の後に重なる)
        m_doc.edit_visual( m_doc.root() ).hit_testable = false;   // ウィンドウの外は選ばない(wants_pointer が false)
        m_doc.edit_layout( m_doc.root() ).align_items = align::start;
        // ui_root: 渡されなければ自分で持つ(この UI だけ。ポップアップのレイヤーも)
        if( settings.root )
        {
            m_root = settings.root;
        }
        else
        {
            m_own_root = std::make_unique<ui_root>( text_engine );
            m_root = m_own_root.get();
        }
        m_layer = m_root->add_layer( m_doc, m_ui, { .order = settings.order, .default_focus = !settings.root } );
        m_menu = std::make_unique<ui::context_menu>( *m_root );
        m_combo = std::make_unique<combo_popup>( *m_root );
    }

    immediate::~immediate()
    {
        m_edit.field.reset();
        m_menu.reset();
        m_combo.reset();
        m_root->remove_layer( m_layer );
    }

    void immediate::set_fonts( const font_library& fonts )
    {
        m_doc.set_fonts( fonts );
        if( m_own_root )
        {
            m_own_root->set_fonts( fonts );
        }
    }

    std::string_view immediate::display_label( std::string_view label ) noexcept
    {
        const std::size_t hidden = label.find( "##" );
        return hidden == std::string_view::npos ? label : label.substr( 0, hidden );
    }

    // --- 1 フレーム ---

    void immediate::begin_frame( const platform::input_state& frame_input, float delta_time )
    {
        NE_ASSERT( m_own_root );   // 共有の ui_root なら begin_frame( dt )
        m_own_root->begin_frame( frame_input, {}, delta_time );
        begin_frame( delta_time );
    }

    void immediate::begin_frame( float delta_time )
    {
        NE_ASSERT( !m_in_frame );
        m_in_frame = true;
        ++m_frame;
        NE_ASSERT( m_font_families.empty() );   // push_font() と pop_font() の数が合わない
        m_font_families.clear();
        // ui_root が振り分けた入力(メニューを出している間のキーはポップアップのレイヤーに行くので、ここの入力フィールドには来ない)
        m_input = &m_root->input( m_layer );
        m_delta_time = delta_time;
        m_ui.process( *m_input, {}, delta_time );
        m_menu->process();
        m_menu_selected = m_menu->selected();
        m_menu_request.reset();
        m_took_press = false;
        for( const event& e : m_ui.events() )
        {
            m_took_press |= e.type == event_type::press && e.target.valid();
        }
        m_containers.clear();
        m_ids.assign( 1, detail::id_seed );
        m_window_stack.clear();
        m_tables.clear();
        m_last = {};
    }

    void immediate::end_frame( glm::vec2 viewport, float scale )
    {
        if( !m_in_frame )
        {
            return;
        }
        m_combo->clear_dismissed();
        if( !m_containers.empty() )
        {
            log_warning( "ui::immediate: end_window() / end_row() が足りません" );
            m_containers.clear();
        }

        // 右クリックのメニュー: 所有者が呼ばれなかったら閉じる
        if( m_menu->is_open() && m_menu_frame != m_frame )
        {
            m_menu->close();
        }

        // 数値の入力: スライダーが呼ばれなかったらやめる
        if( m_edit.field )
        {
            const auto it = m_widgets.find( m_edit.id );
            if( it == m_widgets.end() || it->second.frame != m_frame )
            {
                m_edit.field.reset();   // フィールドの要素も消える
            }
        }

        // 呼ばれなかったウィジェットを消す(ウィンドウを消すと中身も消える)
        for( auto it = m_widgets.begin(); it != m_widgets.end(); )
        {
            if( it->second.frame != m_frame )
            {
                if( m_combo->owner() == it->first )
                {
                    m_combo->close();   // 選択肢を呼ばなくなったら一覧も消す
                }
                m_doc.destroy( it->second.root );   // もう消えていれば何もしない
                it = m_widgets.erase( it );
            }
            else
            {
                ++it;
            }
        }

        m_scale = std::max( scale, 0.01f );
        m_viewport = viewport / m_scale;
        m_doc.update( viewport, scale, m_delta_time );
        if( m_own_root )
        {
            m_own_root->end_frame( viewport, scale );   // ポップアップのレイヤー(右クリックのメニュー)
        }
        m_in_frame = false;
        m_input = nullptr;
    }

    void immediate::paint( draw_list& list ) const
    {
        m_doc.paint( list );   // 入力フィールドのキャレット・選択も重ねる(document_component)
        if( m_own_root )
        {
            m_own_root->paint( list );   // ポップアップのレイヤーは一番手前
        }
    }

    bool immediate::wants_pointer() const noexcept
    {
        return m_ui.wants_pointer() || m_menu->is_open() || m_combo->popup_open();   // ウィンドウの上(interaction)か、メニュー・一覧
    }

    bool immediate::wants_keyboard() const noexcept
    {
        if( m_edit.field )
        {
            return true;   // 数値の入力フィールドがある間(Enter・Esc・外を押すまで)
        }
        // メニュー・選択肢の一覧のキーか、フォーカスが入力フィールドにある(ウィジェットを呼ぶ前の begin_frame() の直後でも分かるよう、
        // interaction のフォーカスで見る)
        return m_menu->is_open() || m_combo->popup_open() || m_ui.wants_keyboard();
    }

    bool immediate::committed_composition() const noexcept
    {
        return m_doc.committed_composition();   // 入力フィールド(text_field)は document に登録されている
    }

    std::optional<rect> immediate::text_input_area() const noexcept
    {
        if( m_edit.field )
        {
            return m_edit.field->caret_rect();
        }
        return m_doc.text_input_area();   // フォーカスのある入力フィールド(document に登録された text_field)
    }

    // --- ID とコンテナ ---

    void immediate::push_id( std::string_view id )
    {
        m_ids.push_back( detail::mix_id( m_ids.empty() ? detail::id_seed : m_ids.back(), id ) );
    }

    void immediate::push_id( i64 id )
    {
        m_ids.push_back( detail::mix_id( m_ids.empty() ? detail::id_seed : m_ids.back(), static_cast<u64>( id ) ) );
    }

    void immediate::pop_id()
    {
        NE_ASSERT( m_ids.size() > 1 );
        if( m_ids.size() > 1 )
        {
            m_ids.pop_back();
        }
    }

    void immediate::push_font( std::string_view family )
    {
        m_font_families.emplace_back( family );
    }

    void immediate::pop_font()
    {
        NE_ASSERT( !m_font_families.empty() );
        if( !m_font_families.empty() )
        {
            m_font_families.pop_back();
        }
    }

    // ウィジェットが持つ字の要素(ルートとウィジェット、題名、表のマス。中に置いたほかのウィジェットは、そのウィジェットが自分で決める)
    void immediate::apply_font_family( widget& w )
    {
        const std::string_view family = m_font_families.empty() ? std::string_view() : std::string_view( m_font_families.back() );
        if( w.family == family )
        {
            return;
        }
        w.family = std::string( family );
        const auto apply = [ & ]( node n ) {
            if( const text_content* content = n ? m_doc.text_settings( n ) : nullptr; content && content->family != family )
            {
                text_content changed;   // 直接指定するのは系統だけ(計算済みのスタイルをコピーすると、規則・受け継ぐ値より強い直接指定になる)
                changed.family = std::string( family );
                m_doc.set_text_content( n, changed );
            }
        };
        apply( w.root );
        apply( w.caption );
        for( const node part : w.parts )
        {
            apply( part );
        }
        for( const node item : w.items )
        {
            apply( item );
        }
    }

    widget_id immediate::make_id( std::string_view label ) const noexcept
    {
        return detail::mix_id( m_ids.empty() ? detail::id_seed : m_ids.back(), label );
    }

    widget_id immediate::auto_id( kind type ) noexcept
    {
        container& c = m_containers.back();
        return detail::mix_id( detail::mix_id( c.id ^ 0x9E3779B97F4A7C15ull, static_cast<u64>( type ) ), static_cast<u64>( c.auto_index++ ) );
    }

    immediate::widget* immediate::find_or_create( widget_id id, kind type, bool& created )
    {
        auto [ it, inserted ] = m_widgets.try_emplace( id );
        widget& w = it->second;
        if( !inserted && w.frame == m_frame )
        {
            if( m_id_conflicts++ == 0 )
            {
                log_warning( "ui::immediate: 同じ ID を1フレームに2回使いました(ラベルに ##番号 を付けるか push_id() で区別してください)" );
            }
            return nullptr;
        }
        if( !inserted && ( w.type != type || !m_doc.alive( w.root ) ) )
        {
            m_doc.destroy( w.root );
            w = widget{};
            inserted = true;
        }
        w.type = type;
        w.frame = m_frame;
        created = inserted;
        return &w;
    }

    void immediate::put( node n )
    {
        container& c = m_containers.back();
        if( n == c.next )
        {
            c.next = m_doc.next_sibling( n );
        }
        else
        {
            m_doc.move( n, c.parent, c.next );   // 今の位置へ(c.next の前。無ければ最後)
        }
        m_last = n;
    }

    node immediate::create_text( node parent, std::string_view utf8, std::string_view classes )
    {
        text_content content;
        content.family = m_font_families.empty() ? std::string() : m_font_families.back();   // 後から足す字の要素(表のマスなど)も今の系統で
        const node n = m_doc.create_text( parent, utf8, content );
        m_doc.set_classes( n, classes );
        return n;
    }

    node immediate::place( widget_id id, const std::function<node( node parent )>& make )
    {
        if( m_containers.empty() || !m_containers.back().parent.valid() )
        {
            return {};
        }
        bool created = false;
        widget* w = find_or_create( id, kind::custom, created );
        if( !w )
        {
            return {};
        }
        if( created )
        {
            w->root = make( m_containers.back().parent );
            ++m_created;
        }
        put( w->root );
        return w->root;
    }

    // --- ウィンドウ ---

    bool immediate::begin_window( std::string_view title, const window_options& options, bool* open )
    {
        const widget_id id = make_id( title );
        m_window_stack.push_back( id );
        m_ids.push_back( id );
        if( !m_in_frame || !m_containers.empty() )
        {
            NE_ASSERT_FAIL( "begin_window() は begin_frame() の後、ほかのウィンドウの外で呼びます" );
            m_containers.push_back( {} );
            return false;
        }

        bool created = false;
        widget* w = find_or_create( id, kind::window, created );
        if( !w )
        {
            m_containers.push_back( {} );
            return false;
        }
        window_state& st = m_windows.try_emplace( id, window_state{ .position = options.position, .size = options.size,
                                                                    .collapsed = options.collapsed } )
                               .first->second;

        if( created )
        {
            build_window( *w, st, title );
        }
        m_doc.set_text( w->caption, display_label( title ) );
        m_last = w->root;
        handle_window_input( *w, st, options, open );
        apply_window_style( *w, st, options, open != nullptr );
        m_containers.push_back( { .parent = w->parts[ 1 ], .next = m_doc.first_child( w->parts[ 1 ] ), .id = id } );
        return !st.collapsed;
    }

    // ウィンドウの要素を作る: 題名の帯(開閉のマーク・題名・閉じるボタン)、中身、右下の大きさを変えるつまみ
    void immediate::build_window( widget& w, window_state& st, std::string_view title )
    {
        layout_style root_layout;
        root_layout.position = position::absolute;
        root_layout.direction = flex_direction::column;
        w.root = m_doc.create( m_doc.root(), "window", root_layout );
        const node root_node = w.root;

        visual_style title_look;
        title_look.draggable = true;
        title_look.cursor = platform::cursor_shape::move;
        const node bar = m_doc.create( root_node, "window-title", detail::row_layout(), title_look );
        const node toggle = m_doc.create_canvas(
            bar,
            [ this, root_node ]( draw_list& list, const canvas_context& c ) {
                const bool expanded = !m_doc.has_class( root_node, "collapsed" );
                const rect r = c.content;
                const glm::vec2 m = ( r.min + r.max ) * 0.5f;
                const float s = std::min( r.width(), r.height() ) * 0.3f;
                const glm::vec2 points[] = { expanded ? m + glm::vec2( -s, -s * 0.5f ) : m + glm::vec2( -s * 0.5f, -s ), m + ( expanded ? glm::vec2( 0, s * 0.5f ) : glm::vec2( s * 0.5f, 0 ) ),
                                             expanded ? m + glm::vec2( s, -s * 0.5f ) : m + glm::vec2( -s * 0.5f, s ) };
                list.add_polyline( points, { .stroke = c.text_color.with_alpha( c.opacity ), .width = 1.5f * c.scale, .cap = line_cap::round } );
            },
            detail::fixed_size( 12.0f, 12.0f ) );
        m_doc.add_class( toggle, "window-toggle" );
        visual_style toggle_look;
        toggle_look.cursor = platform::cursor_shape::hand;
        m_doc.set_visual( toggle, toggle_look );
        layout_style grow;
        grow.flex_grow = 1.0f;
        const node caption = m_doc.create_text( bar, display_label( title ), {}, grow );
        m_doc.set_classes( caption, "t" );
        layout_style close_layout = detail::fixed_size( 16.0f, 16.0f );
        close_layout.justify_content = justify::center;
        close_layout.align_items = align::center;
        const node close = m_doc.create( bar, "window-close", close_layout );
        create_text( close, "×", "t" );

        layout_style content_layout;
        content_layout.direction = flex_direction::column;
        content_layout.align_items = align::start;
        content_layout.overflow = overflow::scroll;
        content_layout.min_height = length::px( 0.0f );
        const node content = m_doc.create( root_node, "window-content", content_layout );

        layout_style grip_layout = detail::fixed_size( 14.0f, 14.0f );
        grip_layout.position = position::absolute;
        grip_layout.inset_specified = { false, false, true, true };   // 右下の角
        visual_style grip_look;
        grip_look.draggable = true;
        grip_look.cursor = platform::cursor_shape::resize_diagonal;   // 右下の角(左上と右下の矢印)
        const node grip = m_doc.create_canvas(
            root_node,
            []( draw_list& list, const canvas_context& c ) {
                const rect r = c.content;
                const line_style s{ .stroke = color::rgba( 0xFFFFFF50 ).with_alpha( c.opacity ), .width = 1.0f * c.scale, .cap = line_cap::round };
                for( const float k : { 0.35f, 0.65f } )
                {
                    list.add_line( glm::vec2( r.max.x - r.width() * k, r.max.y - 3.0f * c.scale ),
                                   glm::vec2( r.max.x - 3.0f * c.scale, r.max.y - r.height() * k ), s );
                }
            },
            grip_layout, grip_look );
        m_doc.add_class( grip, "window-grip" );

        w.parts[ 0 ] = bar;
        w.parts[ 1 ] = content;
        w.parts[ 2 ] = grip;
        w.parts[ 3 ] = close;
        w.toggle = toggle;
        w.caption = caption;
        ++m_created;
        st.applied_position = glm::vec2( -1e9f );   // 新しい要素にはスタイルを書き直す
        st.applied_size = glm::vec2( -1.0f );
        st.applied_limit = -1.0f;
        st.applied_collapsed = -1;
    }

    // 入力(前のフレームのレイアウトで判定したもの): 手前に出す、開閉、閉じる、動かす・大きさを変える。題名の帯は画面の中に残す
    void immediate::handle_window_input( widget& w, window_state& st, const window_options& options, bool* open )
    {
        const node root_node = w.root;
        const node title_bar = w.parts[ 0 ];
        const node grip = w.parts[ 2 ];
        const node close = w.parts[ 3 ];
        if( options.docked )   // 決まった場所: 呼ぶ側の位置と大きさのまま
        {
            st.position = options.position;
            st.size = options.size;
            st.collapsed = false;
            return;
        }
        for( const event& e : m_ui.events() )
        {
            if( e.type == event_type::press && m_doc.within( e.target, root_node ) && m_doc.next_sibling( root_node ).valid() )
            {
                m_doc.move( root_node, m_doc.root() );   // 手前に出す
                break;
            }
        }
        if( m_ui.clicked( w.toggle ) )
        {
            st.collapsed = !st.collapsed;
        }
        if( open && m_ui.clicked( close ) )
        {
            *open = false;
        }
        const glm::vec2 delta = m_ui.drag_delta() / m_scale;
        if( options.resizable && m_ui.dragging( grip ) )
        {
            if( st.size.y <= 0.0f )
            {
                st.size.y = m_doc.bounds( root_node ).height() / m_scale;   // 中身に合わせていた高さから
            }
            st.size = glm::max( st.size + delta, glm::vec2( 120.0f, 60.0f ) );
        }
        else if( m_ui.dragging( title_bar ) )
        {
            st.position += delta;
        }
        // 題名の帯が画面の中に残るように
        st.position.x = std::clamp( st.position.x, 48.0f - st.size.x, std::max( m_viewport.x - 48.0f, 0.0f ) );
        st.position.y = std::clamp( st.position.y, 0.0f, std::max( m_viewport.y - 28.0f, 0.0f ) );
    }

    // スタイル(変わったときだけ書き換える。並べ直しを減らす)
    void immediate::apply_window_style( widget& w, window_state& st, const window_options& options, bool closable )
    {
        const node root_node = w.root;
        const node content = w.parts[ 1 ];
        const node grip = w.parts[ 2 ];
        const node close = w.parts[ 3 ];
        const float limit = options.docked ? std::max( st.size.y, 1.0f ) : std::max( m_viewport.y - st.position.y - 8.0f, 60.0f );
        const int collapsed = st.collapsed ? 1 : 0;
        if( st.applied_position != st.position || st.applied_size != st.size || st.applied_limit != limit || st.applied_collapsed != collapsed )
        {
            layout_style& l = m_doc.edit_layout( root_node );
            l.inset = { st.position.x, st.position.y, 0.0f, 0.0f };
            l.width = length::px( st.size.x );
            l.height = st.size.y > 0.0f && !st.collapsed ? length::px( st.size.y ) : length::automatic();
            l.max_height = length::px( limit );
            layout_style& c = m_doc.edit_layout( content );
            c.display = st.collapsed ? display::none : display::flex;
            c.flex_grow = st.size.y > 0.0f ? 1.0f : 0.0f;
            c.flex_basis = st.size.y > 0.0f ? length::px( 0.0f ) : length::automatic();
            m_doc.edit_layout( grip ).display = st.collapsed || !options.resizable || options.docked ? display::none : display::flex;
            m_doc.edit_layout( w.parts[ 0 ] ).display = options.docked ? display::none : display::flex;
            m_doc.toggle_class( root_node, "collapsed", st.collapsed );
            m_doc.toggle_class( root_node, "docked", options.docked );
            st.applied_position = st.position;
            st.applied_size = st.size;
            st.applied_limit = limit;
            st.applied_collapsed = collapsed;
        }
        if( w.applied_closable != ( closable ? 1 : 0 ) )
        {
            m_doc.edit_layout( close ).display = closable ? display::flex : display::none;
            w.applied_closable = closable ? 1 : 0;
        }
    }

    void immediate::end_window()
    {
        NE_ASSERT( !m_window_stack.empty() && !m_containers.empty() );
        if( !m_containers.empty() )
        {
            m_containers.pop_back();
        }
        if( !m_window_stack.empty() )
        {
            m_window_stack.pop_back();
        }
        pop_id();
    }

    // --- 並べ方 ---

    void immediate::begin_row()
    {
        if( m_containers.empty() || !m_containers.back().parent.valid() )
        {
            m_containers.push_back( {} );
            return;
        }
        const widget_id id = auto_id( kind::row );
        bool created = false;
        widget* w = find_or_create( id, kind::row, created );
        if( !w )
        {
            m_containers.push_back( {} );
            return;
        }
        if( created )
        {
            w->root = m_doc.create( m_containers.back().parent, "row", detail::row_layout() );
            ++m_created;
        }
        put( w->root );
        m_containers.push_back( { .parent = w->root, .next = m_doc.first_child( w->root ), .id = id } );
    }

    void immediate::end_row()
    {
        NE_ASSERT( m_containers.size() > 1 );
        if( m_containers.size() > 1 )
        {
            m_containers.pop_back();
        }
    }

    // 今のコンテナに、ID のウィジェットを置く(作ったばかりなら make で中を作る)。置けなければ nullptr
    bool immediate::can_place() const noexcept
    {
        return m_in_frame && !m_containers.empty() && m_containers.back().parent.valid();
    }

    void immediate::separator()
    {
        if( !can_place() )
        {
            return;
        }
        use( auto_id( kind::separator ), kind::separator, [ & ]( widget& item, node parent ) {
            layout_style l;
            l.height = length::px( 1.0f );
            l.align_self = align::stretch;
            l.margin = edges::symmetric( 0.0f, 3.0f );
            l.flex_shrink = 0.0f;
            item.root = m_doc.create( parent, "separator", l );
        } );
    }

    bool immediate::collapsing_header( std::string_view label, bool default_open )
    {
        if( !can_place() )
        {
            return false;
        }
        widget* w = use( make_id( label ), kind::header, [ & ]( widget& item, node parent ) {
            layout_style l = detail::row_layout();
            l.align_self = align::stretch;
            visual_style v;
            v.focusable = true;
            item.root = m_doc.create( parent, "header", l, v );
            const node root_node = item.root;
            m_doc.create_canvas(
                root_node,
                [ this, root_node ]( draw_list& list, const canvas_context& c ) {
                    const bool open = ( m_doc.state( root_node ) & state_bit::checked ) != 0;
                    const rect r = c.content;
                    const glm::vec2 m = ( r.min + r.max ) * 0.5f;
                    const float s = std::min( r.width(), r.height() ) * 0.3f;
                    const glm::vec2 points[] = { open ? m + glm::vec2( -s, -s * 0.5f ) : m + glm::vec2( -s * 0.5f, -s ), m + ( open ? glm::vec2( 0, s * 0.5f ) : glm::vec2( s * 0.5f, 0 ) ),
                                                 open ? m + glm::vec2( s, -s * 0.5f ) : m + glm::vec2( -s * 0.5f, s ) };
                    list.add_polyline( points, { .stroke = c.text_color.with_alpha( c.opacity ), .width = 1.5f * c.scale, .cap = line_cap::round } );
                },
                detail::fixed_size( 10.0f, 10.0f ) );
            item.parts[ 0 ] = create_text( root_node, display_label( label ), "t" );
            item.open = default_open;
        } );
        if( !w )
        {
            return false;
        }
        if( m_ui.clicked( w->root ) )
        {
            w->open = !w->open;
        }
        m_doc.set_text( w->parts[ 0 ], display_label( label ) );
        m_doc.set_state( w->root, state_bit::checked, w->open );
        return w->open;
    }

    tree_node_result immediate::begin_tree_node( std::string_view label, const tree_node_options& options )
    {
        if( !can_place() )
        {
            return {};
        }
        const widget_id id = make_id( label );
        widget* w = use( id, kind::tree, [ & ]( widget& item, node parent ) {
            layout_style column;
            column.direction = flex_direction::column;
            column.align_self = align::stretch;
            item.root = m_doc.create( parent, "tree", column );
            layout_style row = detail::row_layout( 4.0f );
            row.align_self = align::stretch;
            item.parts[ 0 ] = m_doc.create( item.root, "tree-row", row );
            const node arrow_owner = item.parts[ 0 ];
            item.parts[ 1 ] = m_doc.create_canvas(
                item.parts[ 0 ],
                [ this, arrow_owner ]( draw_list& list, const canvas_context& c ) {
                    if( m_doc.has_class( arrow_owner, "leaf" ) )
                    {
                        return;
                    }
                    const bool open = ( m_doc.state( arrow_owner ) & state_bit::checked ) != 0;
                    const rect r = c.content;
                    const glm::vec2 m = ( r.min + r.max ) * 0.5f;
                    const float s = std::min( r.width(), r.height() ) * 0.3f;
                    const glm::vec2 points[] = { open ? m + glm::vec2( -s, -s * 0.5f ) : m + glm::vec2( -s * 0.5f, -s ),
                                                 m + ( open ? glm::vec2( 0, s * 0.5f ) : glm::vec2( s * 0.5f, 0 ) ),
                                                 open ? m + glm::vec2( s, -s * 0.5f ) : m + glm::vec2( -s * 0.5f, s ) };
                    list.add_polyline( points, { .stroke = c.text_color.with_alpha( c.opacity ), .width = 1.5f * c.scale, .cap = line_cap::round } );
                },
                detail::fixed_size( 10.0f, 10.0f ) );
            item.parts[ 2 ] = create_text( item.parts[ 0 ], display_label( label ), "t" );
            layout_style children;
            children.direction = flex_direction::column;
            children.align_self = align::stretch;
            item.parts[ 3 ] = m_doc.create( item.root, "tree-children", children );
            item.open = options.default_open;
        } );
        if( !w )
        {
            return {};
        }
        tree_node_result out;
        if( !options.leaf && ( m_ui.clicked( w->parts[ 1 ] ) || m_ui.double_clicked( w->parts[ 2 ] ) ) )
        {
            w->open = !w->open;   // マークのクリックか、名前のダブルクリックで開閉
        }
        else if( m_ui.clicked( w->parts[ 0 ] ) )
        {
            out.clicked = true;
        }
        m_doc.set_text( w->parts[ 2 ], display_label( label ) );
        m_doc.toggle_class( w->parts[ 0 ], "leaf", options.leaf );
        m_doc.set_state( w->parts[ 0 ], state_bit::checked, w->open && !options.leaf );
        m_doc.set_state( w->parts[ 0 ], state_bit::selected, options.selected );
        out.open = w->open && !options.leaf;
        if( out.open )
        {
            m_containers.push_back( { .parent = w->parts[ 3 ], .next = m_doc.first_child( w->parts[ 3 ] ), .id = id } );
        }
        return out;
    }

    void immediate::end_tree_node()
    {
        NE_ASSERT( m_containers.size() > 1 );
        if( m_containers.size() > 1 )
        {
            m_containers.pop_back();
        }
    }
}
