#include "ne/ui/dock.h"

#include <algorithm>

namespace ne::ui
{
    namespace
    {
        layout_style grow_column()
        {
            layout_style l;
            l.direction = flex_direction::column;
            l.flex_grow = 1.0f;
            l.flex_basis = length::px( 0.0f );
            l.min_width = length::px( 0.0f );
            l.min_height = length::px( 0.0f );
            return l;
        }
    }

    const style_sheet& dock_space::builtin_style()
    {
        static const builtin_style_sheet builtin_sheet( R"nss(
                .dock-splitter { background: #121419; }
                .dock-splitter:hover { background: #4c8dff66; }
                .dock-splitter:pressed { background: #4c8dffaa; }
                .dock-panel { background: #1b1e25; }
                .dock-tabs { background: #15171c; padding: 0 4px; gap: 2px; }
                .dock-tab { padding: 0 6px 0 12px; gap: 6px; color: #8d93a1; border-radius: 6px 6px 0 0; transition: background 0.1s, color 0.1s; }
                .dock-tab:hover { color: #d9dce4; background: #ffffff0d; }
                .dock-tab.active { color: #eef0f5; background: #1b1e25; }
                .dock-tab-title { font-size: 12px; white-space: nowrap; }
                .dock-tab-close { border-radius: 4px; opacity: 0.55; justify-content: center; align-items: center; }
                .dock-tab-close:hover { opacity: 1; background: #ffffff1f; }
                .dock-preview { background: #4c8dff2e; border: 1px #4c8dffcc; border-radius: 4px; }
            )nss",
                                                  "<ui::dock_space>" );
        return builtin_sheet.sheet;
    }

    dock_space::dock_space( document& doc, interaction& input, node parent, const dock_space_options& options )
        : m_doc( doc ), m_input( input ), m_options( options )
    {
        m_doc.add_style_sheet( builtin_style(), style_layer::component );
        layout_style root_layout = grow_column();
        root_layout.position = position::relative;
        root_layout.overflow = overflow::hidden;
        m_root = m_doc.create( parent, "dock-space", root_layout );
        layout_style hidden;
        hidden.display = display::none;
        m_parking = m_doc.create( m_root, hidden );
        layout_style overlay;
        overlay.position = position::absolute;
        overlay.display = display::none;
        m_preview = m_doc.create( m_root, "dock-preview", overlay );
    }

    dock_space::~dock_space()
    {
        m_doc.destroy( m_root );
    }

    dock_space::panel_entry* dock_space::find( std::string_view id ) noexcept
    {
        const auto it = std::ranges::find( m_panels, id, &panel_entry::id );
        return it != m_panels.end() ? &*it : nullptr;
    }

    const dock_space::panel_entry* dock_space::find( std::string_view id ) const noexcept
    {
        const auto it = std::ranges::find( m_panels, id, &panel_entry::id );
        return it != m_panels.end() ? &*it : nullptr;
    }

    node dock_space::add_panel( std::string_view id, std::string_view title, const dock_panel_options& options )
    {
        if( const panel_entry* existing = find( id ) )
        {
            return existing->content;
        }
        layout_style l = grow_column();
        l.overflow = overflow::hidden;
        const node box = m_doc.create( m_parking, "dock-panel", l );
        m_panels.push_back( { .id = std::string( id ), .title = std::string( title ), .content = box, .options = options } );
        return box;
    }

    void dock_space::remove_panel( std::string_view id )
    {
        const auto it = std::ranges::find( m_panels, id, &panel_entry::id );
        if( it == m_panels.end() )
        {
            return;
        }
        const bool placed = m_layout.contains( id );
        if( placed )
        {
            (void)m_layout.remove( id );
        }
        m_hints.erase( std::string( id ) );
        std::erase( m_close_requests, std::string( id ) );
        if( m_drag.panel == id )
        {
            m_drag = {};
            m_doc.edit_layout( m_preview ).display = display::none;
        }
        const node box = it->content;
        m_panels.erase( it );
        if( placed )
        {
            rebuild();   // タブの要素を作り直す(中身はしまう所へ)
        }
        m_doc.destroy( box );
    }

    void dock_space::set_title( std::string_view id, std::string_view title )
    {
        if( panel_entry* p = find( id ) )
        {
            p->title = std::string( title );
            if( p->title_text )
            {
                m_doc.set_text( p->title_text, title );
            }
        }
    }

    node dock_space::content( std::string_view id ) const noexcept
    {
        const panel_entry* p = find( id );
        return p ? p->content : node{};
    }

    node dock_space::tab( std::string_view id ) const noexcept
    {
        const panel_entry* p = find( id );
        return p ? p->tab : node{};
    }

    node dock_space::splitter( dock_layout::node_id split ) const noexcept
    {
        const auto it = std::ranges::find( m_splits, split, &split_nodes::id );
        return it != m_splits.end() ? it->bar : node{};
    }

    void dock_space::set_layout( dock_layout next )
    {
        for( const std::string& p : next.panels() )
        {
            if( !find( p ) )
            {
                next.remove( p );
            }
        }
        m_layout = std::move( next );
        rebuild();
    }

    void dock_space::show( std::string_view id )
    {
        if( !find( id ) )
        {
            return;
        }
        if( !m_layout.contains( id ) )
        {
            const auto hint = m_hints.find( std::string( id ) );
            const bool placed = hint != m_hints.end() && m_layout.contains( hint->second.neighbor ) &&
                                m_layout.dock( id, m_layout.beside( hint->second ), hint->second.side, hint->second.share );
            if( !placed )
            {
                m_layout.dock( id, dock_layout::none, dock_side::right, m_options.root_share );
            }
            rebuild();
        }
        m_layout.activate( id );
        refresh_tabs();
        m_changed = true;
    }

    void dock_space::hide( std::string_view id )
    {
        if( const auto back = m_layout.remove( id ) )
        {
            m_hints[ std::string( id ) ] = *back;
        }
        rebuild();
        m_changed = true;
    }

    void dock_space::show_beside( std::string_view id, std::string_view neighbor )
    {
        if( !find( id ) )
        {
            return;
        }
        const dock_layout::node_id group = m_layout.group_of( neighbor );
        if( group == dock_layout::none || m_layout.contains( id ) )
        {
            show( id );
            return;
        }
        m_layout.dock( id, group, dock_side::center );
        rebuild();
        m_layout.activate( id );
        refresh_tabs();
        m_changed = true;
    }

    dock_layout dock_space::saved_layout() const
    {
        dock_layout kept = m_layout;
        for( const panel_entry& p : m_panels )
        {
            if( !p.options.saved && kept.contains( p.id ) )
            {
                (void)kept.remove( p.id );
            }
        }
        return kept;
    }

    bool dock_space::visible( std::string_view id ) const noexcept
    {
        return m_layout.is_active( id );
    }

    rect dock_space::content_bounds( std::string_view id ) const noexcept
    {
        const panel_entry* p = find( id );
        return p && visible( id ) ? m_doc.bounds( p->content ) : rect{};
    }

    std::string_view dock_space::panel_at( glm::vec2 point ) const noexcept
    {
        for( const panel_entry& p : m_panels )
        {
            if( visible( p.id ) && m_doc.bounds( p.content ).contains( point ) )
            {
                return p.id;
            }
        }
        return {};
    }

    // --- 要素を作る ---

    void dock_space::rebuild()
    {
        for( panel_entry& p : m_panels )
        {
            m_doc.move( p.content, m_parking );
            p.tab = {};
            p.title_text = {};
            p.close = {};
        }
        if( m_tree )
        {
            m_doc.destroy( m_tree );
            m_tree = {};
        }
        m_groups.clear();
        m_splits.clear();
        if( !m_layout.empty() )
        {
            m_tree = build( m_layout.root(), m_root );
            m_doc.move( m_tree, m_root, m_parking );   // 木 → しまう所 → 落とす先の四角(一番手前)の順
        }
        refresh_tabs();
    }

    node dock_space::build( dock_layout::node_id id, node parent )
    {
        const dock_layout::dock_node& n = m_layout.at( id );
        if( n.kind == dock_layout::node_kind::split )
        {
            layout_style box_layout = grow_column();
            box_layout.direction = n.vertical ? flex_direction::column : flex_direction::row;
            split_nodes s{ .id = id };
            s.box = m_doc.create( parent, n.vertical ? "dock-split vertical" : "dock-split horizontal", box_layout );
            s.first = m_doc.create( s.box, grow_column() );
            layout_style bar_layout;
            bar_layout.flex_shrink = 0.0f;
            ( n.vertical ? bar_layout.height : bar_layout.width ) = length::px( m_options.splitter );
            visual_style bar_look;
            bar_look.draggable = true;
            bar_look.cursor = n.vertical ? platform::cursor_shape::resize_vertical : platform::cursor_shape::resize_horizontal;
            s.bar = m_doc.create( s.box, "dock-splitter", bar_layout, bar_look );
            s.second = m_doc.create( s.box, grow_column() );
            build( n.first, s.first );
            build( n.second, s.second );
            apply_ratio( s );
            m_splits.push_back( s );
            return s.box;
        }

        group_nodes g{ .id = id };
        g.box = m_doc.create( parent, "dock-group", grow_column() );
        layout_style strip_layout;
        strip_layout.direction = flex_direction::row;
        strip_layout.align_items = align::end;
        strip_layout.flex_shrink = 0.0f;
        strip_layout.height = length::px( m_options.tab_height );
        strip_layout.overflow = overflow::hidden;
        g.strip = m_doc.create( g.box, "dock-tabs", strip_layout );
        layout_style body_layout = grow_column();
        body_layout.position = position::relative;
        g.body = m_doc.create( g.box, "dock-body", body_layout );
        for( const std::string& name : n.panels )
        {
            panel_entry* p = find( name );
            if( !p )
            {
                continue;
            }
            layout_style tab_layout;
            tab_layout.direction = flex_direction::row;
            tab_layout.align_items = align::center;
            tab_layout.flex_shrink = 0.0f;
            tab_layout.height = length::px( m_options.tab_height - 4.0f );
            visual_style tab_look;
            tab_look.draggable = true;
            tab_look.cursor = platform::cursor_shape::arrow;
            p->tab = m_doc.create( g.strip, "dock-tab", tab_layout, tab_look );
            p->title_text = m_doc.create_text( p->tab, p->title );
            m_doc.set_classes( p->title_text, "dock-tab-title" );
            if( !p->options.closable )
            {
                m_doc.move( p->content, g.body );
                continue;
            }
            layout_style close_layout;
            close_layout.width = length::px( 16.0f );
            close_layout.height = length::px( 16.0f );
            close_layout.flex_shrink = 0.0f;
            visual_style close_look;
            close_look.cursor = platform::cursor_shape::hand;
            p->close = m_doc.create( p->tab, "dock-tab-close", close_layout, close_look );
            layout_style icon_layout;
            icon_layout.width = length::px( 10.0f );
            icon_layout.height = length::px( 10.0f );
            m_doc.create_icon( p->close, "x", icon_layout );
            m_doc.move( p->content, g.body );
        }
        m_groups.push_back( g );
        return g.box;
    }

    void dock_space::apply_ratio( const split_nodes& s )
    {
        const float ratio = m_layout.at( s.id ).ratio;
        m_doc.edit_layout( s.first ).flex_grow = ratio;
        m_doc.edit_layout( s.second ).flex_grow = 1.0f - ratio;
    }

    void dock_space::refresh_tabs()
    {
        for( panel_entry& p : m_panels )
        {
            const bool active = m_layout.is_active( p.id );
            if( p.tab )
            {
                m_doc.toggle_class( p.tab, "active", active );
            }
            const display mode = active ? display::flex : display::none;
            if( m_doc.layout( p.content ).display != mode )
            {
                m_doc.edit_layout( p.content ).display = mode;
            }
        }
    }

    // --- 入力 ---

    std::string_view dock_space::panel_of_tab( node n ) const noexcept
    {
        for( ; n.valid() && n != m_root; n = m_doc.parent( n ) )
        {
            for( const panel_entry& p : m_panels )
            {
                if( p.tab && p.tab == n )
                {
                    return p.id;
                }
            }
        }
        return {};
    }

    void dock_space::process()
    {
        m_changed = false;
        m_close_requests.clear();
        handle_tab_drag();
        if( !dragging_tab() )
        {
            handle_clicks();
            handle_splitters();
        }
    }

    void dock_space::handle_clicks()
    {
        for( const panel_entry& p : m_panels )
        {
            if( p.close && m_input.clicked( p.close ) )
            {
                if( p.options.confirm_close )
                {
                    m_close_requests.push_back( p.id );   // アプリが確認して閉じる
                    continue;
                }
                hide( std::string( p.id ) );   // 要素を作り直すので、ここで終える
                return;
            }
        }
        for( const event& e : m_input.events() )
        {
            if( e.type != event_type::press || e.button != platform::mouse_button::left )
            {
                continue;
            }
            const std::string_view panel = panel_of_tab( e.target );
            if( !panel.empty() && !m_layout.is_active( panel ) )
            {
                m_layout.activate( panel );
                refresh_tabs();
                m_changed = true;
            }
        }
    }

    void dock_space::handle_splitters()
    {
        const float scale = std::max( m_doc.scale(), 0.01f );
        for( const split_nodes& s : m_splits )
        {
            if( !m_input.dragging( s.bar ) )
            {
                continue;
            }
            const dock_layout::dock_node& n = m_layout.at( s.id );
            const rect box = m_doc.bounds( s.box );
            const float span = ( n.vertical ? box.height() : box.width() ) - m_options.splitter * scale;
            if( span <= 1.0f )
            {
                continue;
            }
            const float delta = n.vertical ? m_input.drag_delta().y : m_input.drag_delta().x;
            const float limit = std::min( 0.5f, m_options.min_size * scale / span );
            const float ratio = std::clamp( n.ratio + delta / span, std::max( limit, dock_layout::min_ratio ), std::min( 1.0f - limit, dock_layout::max_ratio ) );
            if( ratio != n.ratio )
            {
                m_layout.set_ratio( s.id, ratio );
                apply_ratio( s );
                m_changed = true;
            }
        }
    }

    void dock_space::handle_tab_drag()
    {
        const platform::input_state& input = m_input.frame_input();
        bool ended = false;
        for( const event& e : m_input.events() )
        {
            if( e.type == event_type::drag_start && m_drag.panel.empty() )
            {
                const std::string_view panel = panel_of_tab( e.target );
                if( !panel.empty() )
                {
                    m_drag = { .panel = std::string( panel ) };
                    m_layout.activate( panel );
                    refresh_tabs();
                }
            }
            else if( e.type == event_type::drag_end )
            {
                ended = true;
            }
        }
        if( m_drag.panel.empty() )
        {
            return;
        }
        if( input.pressed( platform::key::escape ) )
        {
            m_drag = {};
            show_preview( {} );
            return;
        }
        if( ended || !input.down( platform::mouse_button::left ) )
        {
            const drop_target target = find_target( input.cursor );
            const std::string panel = std::move( m_drag.panel );
            m_drag = {};
            show_preview( {} );
            if( target.valid )
            {
                apply_drop( panel, target );
            }
            return;
        }
        m_drag.target = find_target( input.cursor );
        show_preview( m_drag.target );
    }

    const dock_space::group_nodes* dock_space::group_at( glm::vec2 point ) const noexcept
    {
        for( const group_nodes& g : m_groups )
        {
            if( m_doc.bounds( g.box ).contains( point ) )
            {
                return &g;
            }
        }
        return nullptr;
    }

    dock_space::drop_target dock_space::find_target( glm::vec2 point ) const
    {
        drop_target target;
        const rect whole = m_doc.bounds( m_root );
        if( !whole.contains( point ) || m_drag.panel.empty() )
        {
            return target;
        }
        const float scale = std::max( m_doc.scale(), 0.01f );
        const dock_layout::node_id own = m_layout.group_of( m_drag.panel );
        const bool alone = own != dock_layout::none && m_layout.at( own ).panels.size() == 1 && m_layout.root() == own;

        // 全体の端
        const float edge = m_options.root_edge * scale;
        const glm::vec2 share = whole.size() * m_options.root_share;
        if( !alone )
        {
            if( point.x < whole.min.x + edge )
            {
                return { .side = dock_side::left, .area = { whole.min, { whole.min.x + share.x, whole.max.y } }, .valid = true };
            }
            if( point.x >= whole.max.x - edge )
            {
                return { .side = dock_side::right, .area = { { whole.max.x - share.x, whole.min.y }, whole.max }, .valid = true };
            }
            if( point.y < whole.min.y + edge )
            {
                return { .side = dock_side::top, .area = { whole.min, { whole.max.x, whole.min.y + share.y } }, .valid = true };
            }
            if( point.y >= whole.max.y - edge )
            {
                return { .side = dock_side::bottom, .area = { { whole.min.x, whole.max.y - share.y }, whole.max }, .valid = true };
            }
        }

        const group_nodes* g = group_at( point );
        if( !g )
        {
            return target;
        }
        const bool own_group = g->id == own;
        const std::size_t own_count = own_group ? m_layout.at( own ).panels.size() : 0;
        target.group = g->id;
        const rect body = m_doc.bounds( g->body );

        // タブの列: その位置に入れる
        if( m_doc.bounds( g->strip ).contains( point ) )
        {
            const std::vector<std::string>& names = m_layout.at( g->id ).panels;
            std::size_t index = names.size();
            for( std::size_t i = 0; i < names.size(); ++i )
            {
                const panel_entry* p = find( names[ i ] );
                if( p && p->tab )
                {
                    const rect r = m_doc.bounds( p->tab );
                    if( point.x < ( r.min.x + r.max.x ) * 0.5f )
                    {
                        index = i;
                        break;
                    }
                }
            }
            if( own_group && own_count == 1 )
            {
                return {};
            }
            target.side = dock_side::center;
            target.tab_index = index;
            target.area = body;
            target.valid = true;
            return target;
        }

        // 中身: 端ならその側に分けて、真ん中ならタブとして
        if( !body.contains( point ) || body.empty() )
        {
            return {};
        }
        const glm::vec2 rel = ( point - body.min ) / body.size();
        const float distances[] = { rel.x, 1.0f - rel.x, rel.y, 1.0f - rel.y };
        const dock_side sides[] = { dock_side::left, dock_side::right, dock_side::top, dock_side::bottom };
        const std::size_t nearest = static_cast<std::size_t>( std::ranges::min_element( distances ) - std::begin( distances ) );
        if( distances[ nearest ] < m_options.edge_zone )
        {
            if( own_group && own_count == 1 )
            {
                return {};   // 自分だけの集まりを自分の端に分けても同じ
            }
            target.side = sides[ nearest ];
            const glm::vec2 half = body.size() * 0.5f;
            switch( target.side )
            {
            case dock_side::left: target.area = { body.min, { body.min.x + half.x, body.max.y } }; break;
            case dock_side::right: target.area = { { body.max.x - half.x, body.min.y }, body.max }; break;
            case dock_side::top: target.area = { body.min, { body.max.x, body.min.y + half.y } }; break;
            default: target.area = { { body.min.x, body.max.y - half.y }, body.max }; break;
            }
            target.valid = true;
            return target;
        }
        if( own_group )
        {
            return {};   // 同じ集まりの真ん中: 動かない
        }
        target.side = dock_side::center;
        target.area = body;
        target.valid = true;
        return target;
    }

    void dock_space::show_preview( const drop_target& target )
    {
        layout_style& l = m_doc.edit_layout( m_preview );
        if( !target.valid )
        {
            l.display = display::none;
            return;
        }
        const float scale = std::max( m_doc.scale(), 0.01f );
        const rect whole = m_doc.bounds( m_root );
        l.display = display::flex;
        l.inset = { ( target.area.min.x - whole.min.x ) / scale, ( target.area.min.y - whole.min.y ) / scale, 0.0f, 0.0f };
        l.width = length::px( target.area.width() / scale );
        l.height = length::px( target.area.height() / scale );
    }

    void dock_space::apply_drop( const std::string& panel, const drop_target& target )
    {
        bool done = false;
        if( target.tab_index )
        {
            done = m_layout.insert_tab( panel, target.group, *target.tab_index );
        }
        else if( target.group == dock_layout::none )
        {
            done = m_layout.dock( panel, dock_layout::none, target.side, m_options.root_share );
        }
        else
        {
            done = m_layout.dock( panel, target.group, target.side, 0.5f );
        }
        if( done )
        {
            m_layout.activate( panel );
            rebuild();
            m_changed = true;
        }
    }
}
