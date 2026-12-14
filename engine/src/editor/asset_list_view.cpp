#include "asset_list_view.h"

#include "asset_icons.h"
#include "asset_path.h"
#include "editor_frame.h"   // is_prefab
#include "editor_theme.h"
#include "panel_helpers.h"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

namespace ne::editor
{
    namespace
    {
        constexpr float row_height = 22.0f;   // 論理ピクセル
        constexpr float indent = 12.0f;
        constexpr glm::vec2 tile_size( 84.0f, 80.0f );

        std::size_t icon_of( const asset::asset_entry* entry ) noexcept { return entry != nullptr ? asset_icon_index( entry->type ) : folder_icon_index; }

        constexpr std::string_view style = R"nss(
.assets-crumbs { gap: 2px; padding: 0 6px; }
.assets-crumb { padding: 0 5px; border-radius: 4px; cursor: pointer; font-size: 12px; color: $text-muted; white-space: nowrap; }
.assets-crumb:hover { background: $hover; color: $text; }
.assets-crumb.current { color: $text; }
.assets-crumb-text { font-size: 12px; white-space: nowrap; }
.assets-sep { font-size: 12px; color: $text-off; }
.assets-row { padding: 0 6px; gap: 5px; cursor: pointer; }
.assets-row:hover { background: $hover-faint; }
.assets-row.selected { background: $accent-40; }
.assets-row.draggable { draggable: true; }
.assets-tile { padding: 6px 4px; gap: 4px; border-radius: 6px; cursor: pointer; }
.assets-tile:hover { background: $hover-faint; }
.assets-tile.selected { background: $accent-40; }
.assets-tile.draggable { draggable: true; }
.assets-tile .assets-name { white-space: nowrap; }
.assets-arrow { border-radius: 3px; color: $text-muted; }
.assets-arrow:hover { background: $hover; }
.assets-arrow.leaf .assets-chevron { display: none; }
.assets-icon { color: $text-muted; }
.folder .assets-icon { color: #d9b36a; }
.prefab .assets-icon { color: $accent-text; }
.assets-name { font-size: 12px; color: $text-field; white-space: nowrap; }
.assets-detail { font-size: 11px; color: $text-faint; white-space: nowrap; }
.assets-empty { font-size: 12px; color: $text-faint; padding: 8px 10px; }
.assets-info { font-size: 11px; color: $text-muted; padding: 0 8px; white-space: nowrap; background: #121418; }
.assets-hidden { display: none; }
)nss";
    }

    asset_list_view::asset_list_view( const asset_list_context& context )
        : m_doc( context.doc ),
          m_input( context.input ),
          m_catalog( context.catalog ),
          m_texts( context.texts ),
          m_has_database( context.has_database ),
          m_view( context.view )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_asset_list.nss", style );
        m_crumb_bar = m_doc.create( context.parent, "assets-crumbs", row_layout( 22.0f ) );
        const auto scroll_area = [ & ]( std::string_view classes ) {
            ui::layout_style l = scroll_column();
            l.flex_grow = 1.0f;
            l.flex_basis = ui::length::px( 0.0f );
            return m_doc.create( context.parent, classes, l );
        };
        m_tree_scroll = scroll_area( "assets-tree" );
        m_grid_scroll = scroll_area( "assets-grid" );
        m_empty = m_doc.create_text( context.parent, "" );
        m_doc.set_classes( m_empty, "assets-empty assets-hidden" );
        create_tree();
        create_grid();
        ui::layout_style line = row_layout( 22.0f );
        line.min_width = ui::length::px( 0.0f );
        m_info = m_doc.create_text( context.parent, "", {}, line );
        m_doc.set_classes( m_info, "assets-info" );
        show_view();
        rebuild();
    }

    asset_list_view::~asset_list_view()
    {
        m_grid.reset();
        m_tree.reset();
    }

    void asset_list_view::create_tree()
    {
        m_tree = std::make_unique<ui::virtual_list>(
            m_doc, m_tree_scroll, ui::virtual_list_options{ .estimated_height = row_height, .overscan = 120.0f, .item_classes = "assets-row" },
            []( ui::document& doc, ui::node item ) {
                ui::layout_style& row = doc.edit_layout( item );
                row.direction = ui::flex_direction::row;
                row.align_items = ui::align::center;
                row.height = ui::length::px( row_height );
                ui::layout_style box = fixed_size( 16.0f );
                box.justify_content = ui::justify::center;
                box.align_items = ui::align::center;
                const ui::node arrow = doc.create( item, "assets-arrow", box );
                doc.set_classes( doc.create_icon( arrow, "chevron-right", fixed_size( 11.0f ) ), "assets-chevron" );
                doc.set_classes( doc.create_icon( arrow, "chevron-down", fixed_size( 11.0f ) ), "assets-chevron assets-hidden" );
                for( std::size_t i = 0; i < asset_icon_names.size(); ++i )
                {
                    doc.set_classes( doc.create_icon( item, asset_icon_names[ i ], fixed_size( 14.0f ) ), "assets-icon assets-hidden" );
                }
                ui::layout_style shrink;
                shrink.flex_shrink = 1.0f;
                shrink.min_width = ui::length::px( 0.0f );
                doc.set_classes( doc.create_text( item, "", {}, shrink ), "assets-name" );
                ui::layout_style details;
                details.flex_shrink = 1.0f;
                details.min_width = ui::length::px( 0.0f );
                details.margin.left = 4.0f;
                doc.set_classes( doc.create_text( item, "", {}, details ), "assets-detail" );
            },
            [ this ]( ui::document&, ui::node item, u32 index ) { bind_tree( item, index ); }, &m_input );
    }

    void asset_list_view::create_grid()
    {
        m_grid = std::make_unique<ui::virtual_grid>(
            m_doc, m_grid_scroll,
            ui::virtual_grid_options{ .item_size = tile_size, .gap = glm::vec2( 4.0f ), .padding = ui::edges::all( 6.0f ),
                                      .item_classes = "assets-tile", .focusable_items = false },
            []( ui::document& doc, ui::node item ) {
                ui::layout_style& tile = doc.edit_layout( item );
                tile.direction = ui::flex_direction::column;
                tile.align_items = ui::align::center;
                tile.overflow = ui::overflow::hidden;
                for( std::size_t i = 0; i < asset_icon_names.size(); ++i )
                {
                    doc.set_classes( doc.create_icon( item, asset_icon_names[ i ], fixed_size( 40.0f ) ), "assets-icon assets-hidden" );
                }
                ui::layout_style name;
                name.max_width = ui::length::percent( 100.0f );
                doc.set_classes( doc.create_text( item, "", {}, name ), "assets-name" );
                doc.set_classes( doc.create_text( item, "", {}, name ), "assets-detail assets-hidden" );
            },
            [ this ]( ui::document&, ui::node item, u32 index ) { bind_tile( item, index ); } );
    }

    // --- 入力 ---

    std::optional<u32> asset_list_view::index_in_list( ui::node n ) const
    {
        const bool tree = m_view == asset_view::tree;
        if( !n.valid() || !m_doc.within( n, tree ? m_tree_scroll : m_grid_scroll ) )
        {
            return std::nullopt;
        }
        const u32 index = tree ? m_tree->index_of( n ) : m_grid->index_of( n );
        return index != ui::no_item && index < m_rows.size() ? std::optional<u32>( index ) : std::nullopt;
    }

    std::optional<u32> asset_list_view::row_at( glm::vec2 point ) const
    {
        return index_in_list( m_doc.hit_test( point ) );
    }

    void asset_list_view::process_crumbs()
    {
        for( std::size_t i = 0; i < m_crumbs.size(); ++i )
        {
            if( m_input.clicked( m_crumbs[ i ] ) )
            {
                std::string path;
                for( std::size_t at = 0, n = 0; n < i && at != std::string::npos; ++n )
                {
                    const std::size_t slash = m_folder.find( '/', at );
                    path = m_folder.substr( 0, slash );
                    at = slash == std::string::npos ? slash : slash + 1;
                }
                open_folder( path );
                return;
            }
        }
    }

    std::vector<asset_list_event> asset_list_view::process( const platform::input_state& raw )
    {
        const select_mode mode = raw.down( platform::key::control ) ? select_mode::toggle
                               : raw.down( platform::key::shift )   ? select_mode::range
                                                                    : select_mode::replace;
        process_crumbs();
        std::vector<asset_list_event> out;
        const bool tree = m_view == asset_view::tree;
        const ui::node area = tree ? m_tree_scroll : m_grid_scroll;
        for( const ui::event& e : m_input.events() )
        {
            if( m_input.handled( e ) || !m_doc.within( e.target, area ) )
            {
                continue;
            }
            const std::optional<u32> index = index_in_list( e.target );
            const asset_row* row = index ? &m_rows[ *index ] : nullptr;
            switch( e.type )
            {
            case ui::event_type::click:
                if( row != nullptr && tree && row->has_children && m_doc.within( e.target, m_doc.first_child( m_tree->node_of( *index ) ) ) )
                {
                    toggle_folder( std::string( row->folder ) );   // ▸
                    return out;
                }
                select_row( index, index ? mode : select_mode::replace );   // 何も無い所: 選ばない
                break;
            case ui::event_type::double_click:
                if( row == nullptr )
                {
                    break;
                }
                if( row->entry != nullptr )
                {
                    out.push_back( { .kind = asset_list_event_kind::activate, .index = index } );
                }
                else
                {
                    if( !tree )
                    {
                        open_folder( std::string( row->folder ) );
                    }
                    else if( row->has_children )
                    {
                        toggle_folder( std::string( row->folder ) );
                    }
                    return out;   // 並びが変わった
                }
                break;
            case ui::event_type::context_menu:
                if( row != nullptr && !is_chosen( *row ) )
                {
                    select_row( index );   // 選んでいるものの上なら、選んだまま(まとめて削除)
                }
                out.push_back( { .kind = asset_list_event_kind::context_menu, .index = index, .position = e.position, .source = e.source } );
                break;
            case ui::event_type::drag_start:
                if( row != nullptr && !( row->entry == nullptr && row->folder.empty() ) )   // ルート(assets)は動かさない
                {
                    if( !is_chosen( *row ) )
                    {
                        select_row( index );   // 選んでいるものなら、選んだまま(まとめて動かす)
                    }
                    out.push_back( { .kind = asset_list_event_kind::drag_start, .index = index } );
                }
                break;
            case ui::event_type::drag_end: out.push_back( { .kind = asset_list_event_kind::drag_end, .position = e.position } ); break;
            default: break;
            }
        }
        return out;
    }

    void asset_list_view::refresh()
    {
        if( m_catalog.revision() != m_shown_revision )
        {
            rebuild();
        }
    }

    void asset_list_view::update( ui::node focus )
    {
        m_tree->update( focus );
        m_grid->update( focus );
    }

    // --- 見せ方 ---

    void asset_list_view::show_view()
    {
        const bool tree = m_view == asset_view::tree;
        m_doc.toggle_class( m_tree_scroll, "assets-hidden", !tree );
        m_doc.toggle_class( m_grid_scroll, "assets-hidden", tree );
        m_doc.toggle_class( m_crumb_bar, "assets-hidden", tree );
    }

    void asset_list_view::set_view( asset_view next_view )
    {
        if( next_view == m_view )
        {
            return;
        }
        m_view = next_view;
        show_view();
        rebuild();
        if( const std::optional<u32> row = selected() )
        {
            if( m_view == asset_view::tree )
            {
                m_tree->scroll_to( *row );
            }
            else
            {
                m_grid->scroll_to( *row );
            }
        }
    }

    void asset_list_view::set_query( std::string lower_query )
    {
        m_query = std::move( lower_query );
        rebuild();
    }

    void asset_list_view::set_type( std::string filter )
    {
        m_type = std::move( filter );
        rebuild();
    }

    void asset_list_view::open_folder( std::string_view path )
    {
        m_folder = std::string( path );
        m_query.clear();
        m_selection.clear();
        m_anchor.reset();
        if( m_view == asset_view::tree )
        {
            reveal( path );
            m_selection.push_back( { .path = m_folder, .folder = true } );
        }
        rebuild();
        if( const std::optional<u32> row = selected() )
        {
            m_tree->scroll_to( *row );
        }
    }

    void asset_list_view::reveal( std::string_view path )
    {
        for( std::string at( path ); !at.empty(); at = std::string( asset_path::parent( at ) ) )
        {
            m_expanded.insert( std::string( asset_path::parent( at ) ) );
        }
    }

    void asset_list_view::toggle_folder( const std::string& path )
    {
        if( !m_expanded.erase( path ) )
        {
            m_expanded.insert( path );
        }
        rebuild();
    }

    // --- 選ぶ ---

    asset_item asset_list_view::item_of( const asset_row& row )
    {
        return row.entry != nullptr ? asset_item{ .path = row.entry->source } : asset_item{ .path = row.folder, .folder = true };
    }

    bool asset_list_view::is_selected( const asset_item& item ) const noexcept
    {
        return std::ranges::find( m_selection, item ) != m_selection.end();
    }

    bool asset_list_view::is_chosen( const asset_row& row ) const noexcept
    {
        return std::ranges::any_of( m_selection, [ & ]( const asset_item& item ) {
            return item.folder == ( row.entry == nullptr ) && item.path == ( row.entry != nullptr ? std::string_view( row.entry->source ) : std::string_view( row.folder ) );
        } );
    }

    // 選んでいるものを替える(マークの変わる行だけ描き直す)
    void asset_list_view::set_selection( std::vector<asset_item> next )
    {
        m_selection = std::move( next );
        if( m_view == asset_view::tree )
        {
            m_tree->refresh_all();
        }
        else
        {
            m_grid->refresh_all();
        }
        update_info();
    }

    void asset_list_view::choose( std::optional<std::string> source, std::optional<std::string> folder )
    {
        std::vector<asset_item> next;
        if( source )
        {
            next.push_back( { .path = std::move( *source ) } );
        }
        else if( folder )
        {
            next.push_back( { .path = std::move( *folder ), .folder = true } );
        }
        m_anchor = next.empty() ? std::nullopt : std::optional<asset_item>( next.back() );
        set_selection( std::move( next ) );
    }

    void asset_list_view::select_row( std::optional<u32> index, select_mode mode )
    {
        if( !index || *index >= m_rows.size() )
        {
            choose( std::nullopt, std::nullopt );
            return;
        }
        const asset_row& row = m_rows[ *index ];
        const asset_item item = item_of( row );
        if( m_view == asset_view::tree )
        {
            m_folder = row.entry == nullptr ? row.folder : std::string( asset_path::parent( row.entry->source ) );   // セルに替えたらここから
        }
        std::vector<asset_item> next;
        switch( mode )
        {
        case select_mode::replace: next = { item }; break;
        case select_mode::toggle:
            next = m_selection;
            if( const auto at = std::ranges::find( next, item ); at != next.end() )
            {
                next.erase( at );   // 外す
            }
            else
            {
                next.push_back( item );
            }
            break;
        case select_mode::range:
        {
            // 起点の行からこの行まで(起点が見えていなければこの行だけ)
            const u32 from = m_anchor ? row_of( *m_anchor ).value_or( *index ) : *index;
            const u32 step = from <= *index ? 1u : static_cast<u32>( -1 );
            for( u32 i = from;; i += step )
            {
                next.push_back( item_of( m_rows[ i ] ) );
                if( i == *index )
                {
                    break;
                }
            }
            set_selection( std::move( next ) );
            return;   // 起点は変えない
        }
        }
        m_anchor = item;
        set_selection( std::move( next ) );
    }

    void asset_list_view::select_items( std::vector<asset_item> items )
    {
        m_anchor = items.empty() ? std::nullopt : std::optional<asset_item>( items.back() );
        set_selection( std::move( items ) );
    }

    void asset_list_view::select_all()
    {
        std::vector<asset_item> next;
        for( const asset_row& row : m_rows )
        {
            if( !( row.entry == nullptr && row.folder.empty() ) )   // ルート(assets)は選ばない
            {
                next.push_back( item_of( row ) );
            }
        }
        set_selection( std::move( next ) );
    }

    std::optional<u32> asset_list_view::selected() const noexcept
    {
        return m_selection.empty() ? std::nullopt : row_of( m_selection.back() );
    }

    std::optional<u32> asset_list_view::row_of( const asset_item& item ) const noexcept
    {
        const string_map<u32>& table = item.folder ? m_folder_rows : m_entry_rows;
        const auto it = table.find( std::string_view( item.path ) );
        return it != table.end() ? std::optional<u32>( it->second ) : std::nullopt;
    }

    const asset::asset_entry* asset_list_view::chosen_entry() const
    {
        return !m_selection.empty() && !m_selection.back().folder ? m_catalog.find( m_selection.back().path ) : nullptr;
    }

    std::optional<std::string> asset_list_view::chosen_folder() const
    {
        return !m_selection.empty() && m_selection.back().folder ? std::optional<std::string>( m_selection.back().path ) : std::nullopt;
    }

    void asset_list_view::folder_renamed( std::string_view from, std::string_view to )
    {
        std::set<std::string> expanded;
        for( const std::string& path : m_expanded )
        {
            expanded.insert( asset_path::is_inside( path, from ) && !from.empty() ? asset_path::rebase( path, from, to ) : path );
        }
        m_expanded = std::move( expanded );
        if( asset_path::is_inside( m_folder, from ) )
        {
            m_folder = asset_path::rebase( m_folder, from, to );
        }
        for( asset_item& item : m_selection )
        {
            if( asset_path::is_inside( item.path, from ) )
            {
                item.path = asset_path::rebase( item.path, from, to );
            }
        }
    }

    void asset_list_view::folder_removed( std::string_view folder )
    {
        std::erase_if( m_expanded, [ & ]( const std::string& path ) { return !path.empty() && asset_path::is_inside( path, folder ); } );
        if( asset_path::is_inside( m_folder, folder ) )
        {
            m_folder = std::string( asset_path::parent( folder ) );
        }
        std::erase_if( m_selection, [ & ]( const asset_item& item ) { return asset_path::is_inside( item.path, folder ); } );
    }

    // --- 並び ---

    bool asset_list_view::matches( const asset::asset_entry& entry ) const
    {
        return ( m_type.empty() || entry.type == m_type ) &&
               ( m_query.empty() || ascii_lower( asset_path::name( entry.source ) ).find( m_query ) != std::string::npos );
    }

    void asset_list_view::add_folder_contents( const std::string& path, u32 depth )
    {
        const asset_catalog::folder* f = m_catalog.find_folder( path );
        if( f == nullptr )
        {
            return;
        }
        for( const std::string& child : f->children )
        {
            if( m_view == asset_view::tree )
            {
                add_tree_folder( child, depth );
            }
            else
            {
                m_rows.push_back( { .folder = child } );
            }
        }
        for( const asset::asset_entry* entry : f->entries )
        {
            if( matches( *entry ) )
            {
                m_rows.push_back( { .entry = entry, .depth = depth } );
            }
        }
    }

    void asset_list_view::add_tree_folder( const std::string& path, u32 depth )
    {
        const asset_catalog::folder* f = m_catalog.find_folder( path );
        const bool has_children = f != nullptr && ( !f->children.empty() || !f->entries.empty() );
        const bool open = has_children && m_expanded.contains( path );
        m_rows.push_back( { .folder = path, .depth = depth, .has_children = has_children, .expanded = open } );
        if( open )
        {
            add_folder_contents( path, depth + 1 );
        }
    }

    // 検索: 全部のフォルダから(フォルダの順、中は名前の順)
    void asset_list_view::add_matches()
    {
        for( const auto& [ path, f ] : m_catalog.folders() )
        {
            for( const asset::asset_entry* entry : f.entries )
            {
                if( matches( *entry ) )
                {
                    m_rows.push_back( { .entry = entry } );
                }
            }
        }
    }

    void asset_list_view::rebuild()
    {
        m_shown_revision = m_catalog.revision();
        if( !m_catalog.has_folder( m_folder ) )
        {
            m_folder.clear();   // 無くなった
        }
        m_rows.clear();
        if( !m_query.empty() )
        {
            add_matches();
        }
        else if( m_view == asset_view::tree )
        {
            add_tree_folder( std::string(), 0 );
        }
        else
        {
            add_folder_contents( m_folder, 0 );
        }
        index_rows();
        const u32 count = static_cast<u32>( m_rows.size() );
        m_tree->set_count( m_view == asset_view::tree ? count : 0 );
        m_grid->set_count( m_view == asset_view::icons ? count : 0 );
        m_tree->refresh_all();
        m_grid->refresh_all();
        const bool empty = m_view == asset_view::tree && m_query.empty() ? m_catalog.empty() : m_rows.empty();
        m_doc.toggle_class( m_empty, "assets-hidden", !empty );
        if( empty )
        {
            m_doc.set_text( m_empty, m_texts( !m_has_database && m_catalog.empty() ? "assets.no_database"
                                              : m_query.empty() && m_type.empty()   ? "assets.empty"
                                                                                    : "assets.no_match" ) );
        }
        // 無くなったアセットと、見えなくなったフォルダは外す
        std::erase_if( m_selection, [ & ]( const asset_item& item ) {
            return item.folder ? !m_folder_rows.contains( item.path ) : m_catalog.find( item.path ) == nullptr;
        } );
        rebuild_crumbs();
        update_info();
    }

    void asset_list_view::index_rows()
    {
        m_entry_rows.clear();
        m_folder_rows.clear();
        for( u32 i = 0; i < m_rows.size(); ++i )
        {
            const asset_row& row = m_rows[ i ];
            if( row.entry != nullptr )
            {
                m_entry_rows.emplace( row.entry->source, i );   // 同じものは並ばない(あれば最初の行)
            }
            else
            {
                m_folder_rows.emplace( row.folder, i );
            }
        }
    }

    void asset_list_view::rebuild_crumbs()
    {
        m_crumbs.clear();
        while( const ui::node child = m_doc.first_child( m_crumb_bar ) )
        {
            m_doc.destroy( child );
        }
        if( m_view != asset_view::icons )
        {
            return;
        }
        // assets › a › b(押すとそのフォルダ)
        std::vector<std::string> paths{ std::string() };
        for( std::size_t at = 0; !m_folder.empty() && at != std::string::npos; )
        {
            const std::size_t slash = m_folder.find( '/', at );
            paths.push_back( m_folder.substr( 0, slash ) );
            at = slash == std::string::npos ? slash : slash + 1;
        }
        for( std::size_t i = 0; i < paths.size(); ++i )
        {
            if( i > 0 )
            {
                m_doc.set_classes( m_doc.create_text( m_crumb_bar, "›" ), "assets-sep" );
            }
            const ui::node crumb_node = m_doc.create( m_crumb_bar, i + 1 == paths.size() ? "assets-crumb current" : "assets-crumb", row_layout( 18.0f ) );
            m_doc.set_classes( m_doc.create_text( crumb_node, paths[ i ].empty() ? m_texts( "assets.root" ) : asset_path::name( paths[ i ] ) ), "assets-crumb-text" );
            m_crumbs.push_back( crumb_node );
        }
    }

    void asset_list_view::bind_common( ui::node item, u32 index, ui::node icons_first, ui::node name, ui::node details )
    {
        const asset_row& row = m_rows[ index ];
        const std::size_t icon = icon_of( row.entry );
        ui::node n = icons_first;
        for( std::size_t i = 0; i < asset_icon_names.size(); ++i, n = m_doc.next_sibling( n ) )
        {
            m_doc.toggle_class( n, "assets-hidden", i != icon );
        }
        if( row.entry == nullptr )
        {
            m_doc.set_text( name, row.folder.empty() ? m_texts( "assets.root" ) : asset_path::name( row.folder ) );
            m_doc.set_text( details, "" );
        }
        else
        {
            m_doc.set_text( name, asset_path::name( row.entry->source ) );
            const std::string_view dir = asset_path::parent( row.entry->source );
            // 検索中は置き場のフォルダ、そうでなければ種類
            m_doc.set_text( details, m_query.empty() ? std::string_view( row.entry->type ) : dir.empty() ? m_texts( "assets.root" ) : dir );
        }
        m_doc.toggle_class( item, "folder", row.entry == nullptr );
        m_doc.toggle_class( item, "prefab", is_prefab( row.entry ) );
        m_doc.toggle_class( item, "draggable", !( row.entry == nullptr && row.folder.empty() ) );   // 置けるもの(プレハブとメッシュ)はシーンへ、ほかはインスペクタのフィールドやフォルダへ。ルートは動かさない
        m_doc.toggle_class( item, "selected", is_chosen( row ) );
    }

    void asset_list_view::bind_tree( ui::node item, u32 index )
    {
        const asset_row& row = m_rows[ index ];
        const float left = 4.0f + indent * static_cast<float>( row.depth );
        if( m_doc.layout( item ).padding.left != left )
        {
            m_doc.edit_layout( item ).padding.left = left;
        }
        const ui::node arrow = m_doc.first_child( item );
        const ui::node collapsed = m_doc.first_child( arrow );
        const ui::node open = m_doc.next_sibling( collapsed );
        m_doc.toggle_class( arrow, "leaf", !row.has_children );
        m_doc.toggle_class( collapsed, "assets-hidden", row.expanded );
        m_doc.toggle_class( open, "assets-hidden", !row.expanded );
        ui::node name = m_doc.next_sibling( arrow );
        for( std::size_t i = 0; i < asset_icon_names.size(); ++i )
        {
            name = m_doc.next_sibling( name );
        }
        bind_common( item, index, m_doc.next_sibling( arrow ), name, m_doc.next_sibling( name ) );
    }

    void asset_list_view::bind_tile( ui::node item, u32 index )
    {
        ui::node name = m_doc.first_child( item );
        for( std::size_t i = 0; i < asset_icon_names.size(); ++i )
        {
            name = m_doc.next_sibling( name );
        }
        const ui::node details = m_doc.next_sibling( name );
        bind_common( item, index, m_doc.first_child( item ), name, details );
        m_doc.toggle_class( details, "assets-hidden", m_query.empty() );   // セルでは検索中だけ置き場を添える
    }

    ui::node asset_list_view::row_node( u32 index ) const noexcept
    {
        return m_view == asset_view::tree ? m_tree->node_of( index ) : m_grid->node_of( index );
    }

    void asset_list_view::update_info()
    {
        std::string line;
        if( m_selection.size() > 1 )
        {
            line = m_texts.format( "assets.selected_count", m_selection.size() );
        }
        else if( const asset::asset_entry* entry = chosen_entry() )
        {
            line = std::format( "{} · {} · {}", entry->type, entry->source, entry->id.to_string() );
            if( entry->path.empty() )
            {
                line += std::format( " · {}", m_texts( "assets.not_cooked" ) );   // 作った・取り込んだばかりで変換していない
            }
        }
        else if( const std::optional<std::string> folder = chosen_folder() )
        {
            line = folder->empty() ? std::string( m_texts( "assets.root" ) ) : *folder;
        }
        else if( m_has_database || !m_catalog.empty() )
        {
            line = m_texts.format( "assets.count", std::ranges::count_if( m_rows, []( const asset_row& r ) { return r.entry != nullptr; } ) );
        }
        m_doc.set_text( m_info, line );
    }
}
