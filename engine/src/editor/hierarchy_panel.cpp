#include "hierarchy_panel.h"
#include "entity_label.h"
#include "hierarchy_rows.h"
#include "ne/editor/asset_placement.h"

#include "editor_theme.h"
#include "panel_helpers.h"

#include "entity_duplicate.h"

#include "ne/asset/asset_database.h"
#include "ne/core/log.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"
#include "ne/scene/prefab.h"
#include "ne/scene/scene_file.h"

#include <algorithm>
#include <iterator>
#include <string_view>

namespace ne::editor
{
    using hierarchy_rows::arrow_size;
    using hierarchy_rows::indent;
    using hierarchy_rows::row_height;
    using hierarchy_rows::row_padding;

    namespace
    {
        // メニューの項目の id
        constexpr u32 menu_create = 1;
        constexpr u32 menu_create_child = 2;
        constexpr u32 menu_rename = 3;
        constexpr u32 menu_delete = 4;
        constexpr u32 menu_duplicate = 5;
        constexpr u32 menu_cut = 6;
        constexpr u32 menu_copy = 7;
        constexpr u32 menu_paste = 8;
        constexpr u32 menu_paste_child = 9;
        constexpr u32 menu_asset_first = 100;

        constexpr std::string_view style = R"nss(
.hierarchy-bar { gap: 6px; padding: 6px; }
.hierarchy-field { padding: 0 8px; border-radius: 5px; background: $field; border: 1px $border; }
.hierarchy-field:focus { border-color: $accent; }
.hierarchy-add { border-radius: 5px; cursor: pointer; color: $text-body; }
.hierarchy-add:hover { background: $hover; }
.hierarchy-add:pressed { background: $hover-soft; }
.tree.drop-root { background: $accent-14; }
.tree-row { padding-right: 6px; cursor: pointer; draggable: true; }
.tree-row:hover { background: $hover-faint; }
.tree-row.selected { background: $accent-40; }
.tree-row.primary { background: #4c8dff66; }
.tree-row.drop-target { background: $accent-33; }
.tree-arrow { border-radius: 3px; color: $text-muted; }
.tree-arrow:hover { background: $hover; color: $text; }
.tree-arrow.leaf .tree-icon { display: none; }
.tree-label { font-size: 13px; color: $text-field; white-space: nowrap; }
.tree-detail { font-size: 12px; color: $text-faint; white-space: nowrap; }
.tree-empty { font-size: 12px; color: $text-faint; padding: 8px 10px; }
.tree-rename { padding: 0 4px; border-radius: 3px; background: $field; border: 1px $accent; }
.tree-drop-line { background: $accent; border-radius: 1px; pointer-events: none; }
.tree-hidden { display: none; }
)nss";

        std::vector<entt::entity> alive_sorted( const entt::registry& registry )
        {
            std::vector<entt::entity> out;
            for( const auto [ e ] : registry.storage<entt::entity>()->each() )
            {
                out.push_back( e );
            }
            std::ranges::sort( out, []( entt::entity a, entt::entity b ) { return entt::to_entity( a ) < entt::to_entity( b ); } );
            return out;
        }
    }

    hierarchy_panel::hierarchy_panel( const hierarchy_context& context )
        : m_doc( context.doc ),
          m_input( context.input ),
          m_texts( context.texts ),
          m_registry( context.registry ),
          m_components( context.components ),
          m_assets( context.assets ),
          m_clipboard( context.clipboard ),
          m_content( context.content ),
          m_menu( context.root )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_hierarchy.nss", style );

        ui::layout_style& column = m_doc.edit_layout( m_content );
        column.direction = ui::flex_direction::column;

        // 上のフィールド: 検索と「＋」
        ui::layout_style bar;
        bar.direction = ui::flex_direction::row;
        bar.align_items = ui::align::center;
        bar.flex_shrink = 0.0f;
        const ui::node top = m_doc.create( m_content, "hierarchy-bar", bar );
        ui::layout_style field;
        field.flex_grow = 1.0f;
        field.min_width = ui::length::px( 0.0f );
        field.height = ui::length::px( 24.0f );
        m_search = std::make_unique<ui::text_field>( m_doc, m_input, top, editor_field_options( 13.0f, m_clipboard, m_texts( "hierarchy.search" ) ), field );
        m_doc.add_class( m_search->box(), "hierarchy-field" );
        ui::layout_style add;
        add.width = ui::length::px( 24.0f );
        add.height = ui::length::px( 24.0f );
        add.flex_shrink = 0.0f;
        add.justify_content = ui::justify::center;
        add.align_items = ui::align::center;
        m_add = m_doc.create( top, "hierarchy-add", add );
        ui::layout_style icon;
        icon.width = ui::length::px( 14.0f );
        icon.height = ui::length::px( 14.0f );
        m_doc.create_icon( m_add, "plus", icon );

        // 木
        ui::layout_style tree;
        tree.direction = ui::flex_direction::column;
        tree.flex_grow = 1.0f;
        tree.flex_basis = ui::length::px( 0.0f );
        tree.min_height = ui::length::px( 0.0f );
        tree.overflow = ui::overflow::scroll;
        tree.scrollbar_gutter = true;   // 選んだ行の背景をスクロールバーと重ねない
        m_scroll = m_doc.create( m_content, "tree", tree );
        m_empty = m_doc.create_text( m_scroll, "" );
        m_doc.set_classes( m_empty, "tree-empty tree-hidden" );
        m_list = std::make_unique<ui::virtual_list>(
            m_doc, m_scroll, ui::virtual_list_options{ .estimated_height = row_height, .overscan = 120.0f, .item_classes = "tree-row" },
            []( ui::document& doc, ui::node item ) {
                ui::layout_style& row = doc.edit_layout( item );
                row.direction = ui::flex_direction::row;
                row.align_items = ui::align::center;
                row.height = ui::length::px( row_height );
                row.gap = glm::vec2( 4.0f );
                ui::layout_style box;
                box.width = ui::length::px( arrow_size );
                box.height = ui::length::px( arrow_size );
                box.flex_shrink = 0.0f;
                box.justify_content = ui::justify::center;
                box.align_items = ui::align::center;
                const ui::node arrow = doc.create( item, "tree-arrow", box );
                ui::layout_style glyph;
                glyph.width = ui::length::px( 12.0f );
                glyph.height = ui::length::px( 12.0f );
                doc.set_classes( doc.create_icon( arrow, "chevron-right", glyph ), "tree-icon" );
                doc.set_classes( doc.create_icon( arrow, "chevron-down", glyph ), "tree-icon tree-hidden" );
                ui::layout_style shrink;
                shrink.flex_shrink = 1.0f;
                shrink.min_width = ui::length::px( 0.0f );
                doc.set_classes( doc.create_text( item, "", {}, shrink ), "tree-label" );
                doc.set_classes( doc.create_text( item, "", {}, shrink ), "tree-detail tree-hidden" );
            },
            [ this ]( ui::document&, ui::node item, u32 index ) { bind( item, index ); }, &m_input );

        // 名前を変えるフィールド(木の中身の上に重ねる。行と一緒にスクロールする)
        ui::layout_style rename;
        rename.position = ui::position::absolute;
        rename.height = ui::length::px( row_height - 2.0f );
        m_rename = std::make_unique<ui::text_field>( m_doc, m_input, m_list->content(), editor_field_options( 13.0f, m_clipboard ), rename );
        m_doc.add_class( m_rename->box(), "tree-rename" );
        m_doc.add_class( m_rename->box(), "tree-hidden" );

        // 並べ替えの線(同じく木の中身の上に重ねる)
        ui::layout_style line;
        line.position = ui::position::absolute;
        line.height = ui::length::px( 2.0f );
        m_drop_line = m_doc.create( m_list->content(), "tree-drop-line", line );
        m_doc.add_class( m_drop_line, "tree-hidden" );

        connect();
    }

    hierarchy_panel::~hierarchy_panel()
    {
        m_connections.clear();
        m_rename.reset();
        m_list.reset();
        m_search.reset();
    }

    void hierarchy_panel::connect()
    {
        m_connections.emplace_back( m_registry.on_construct<entt::entity>().connect<&hierarchy_panel::on_change>( *this ) );
        m_connections.emplace_back( m_registry.on_destroy<entt::entity>().connect<&hierarchy_panel::on_change>( *this ) );
        m_connections.emplace_back( m_registry.on_construct<scene::entity_name>().connect<&hierarchy_panel::on_change>( *this ) );
        m_connections.emplace_back( m_registry.on_update<scene::entity_name>().connect<&hierarchy_panel::on_change>( *this ) );
        m_connections.emplace_back( m_registry.on_destroy<scene::entity_name>().connect<&hierarchy_panel::on_change>( *this ) );
        m_connections.emplace_back( m_registry.on_update<scene::transform>().connect<&hierarchy_panel::on_transform>( *this ) );
    }

    bool hierarchy_panel::typing() const noexcept
    {
        return m_search->focused() || renaming();
    }

    std::optional<u32> hierarchy_panel::row_of( entt::entity e ) const noexcept
    {
        const auto it = m_row_index.find( e );
        return it != m_row_index.end() ? std::optional<u32>( it->second ) : std::nullopt;
    }

    void hierarchy_panel::set_expanded( entt::entity e, bool open )
    {
        if( open ? m_expanded.insert( e ).second : m_expanded.erase( e ) > 0 )
        {
            m_dirty = true;
        }
    }

    // --- 1 フレーム ---

    void hierarchy_panel::process( const editor_frame& frame )
    {
        const platform::input_state& raw = frame.raw;
        const platform::input_state& input = frame.input;
        selection& selected = frame.selected;
        // アセットのパネルから置けるもの(プレハブとメッシュ)をドラッグしている間は、落とす所を出す
        m_external = is_placeable( frame.drag.asset ) ? std::optional<glm::vec2>( raw.cursor ) : std::nullopt;
        selected.validate( m_registry );
        // パネルを押したか、ほかを押したか(メニューを押したのは数えない)
        const auto press = std::ranges::find_if( raw.pointer_events, []( const platform::pointer_event& p ) { return p.down; } );
        if( press != raw.pointer_events.end() && !m_menu.is_open() )
        {
            m_active = m_doc.bounds( m_content ).contains( press->position );
        }

        m_search->process();
        if( m_search->changed() )
        {
            m_query = ascii_lower( m_search->text() );
            m_dirty = true;
        }
        if( renaming() )
        {
            m_rename->process();
            const bool left = m_rename_commit.left( *m_rename );
            if( m_rename->submitted() )
            {
                end_rename( true );
            }
            else if( input.pressed( platform::key::escape ) )
            {
                end_rename( false );
            }
            else if( left )
            {
                end_rename( true );   // 外を押した
            }
        }

        m_menu.process();
        handle_menu( selected );
        if( m_input.clicked( m_add ) )
        {
            const ui::rect r = m_doc.bounds( m_add );
            open_menu( entt::entity( entt::null ), glm::vec2( r.min.x, r.max.y ), ui::input_source::pointer );
        }
        m_view = &selected;
        handle_events( input, selected );
        update_drag( input );
        handle_keys( input, selected );

        // 外で選んだものが変わった: 先祖を開いて見せる
        if( selected.revision() != m_seen_revision )
        {
            m_seen_revision = selected.revision();
            if( !selected.empty() )
            {
                reveal( selected.entity() );
            }
        }
        if( m_dirty || parents_changed() )
        {
            rebuild();
        }
        m_moved.clear();
        if( selected.revision() != m_shown_revision )
        {
            m_shown_revision = selected.revision();
            m_list->refresh_all();   // 見えている行だけ bind し直す
        }
        if( m_scroll_to != entt::null )
        {
            if( const auto row = row_of( m_scroll_to ) )
            {
                m_list->scroll_to( *row );
            }
            m_scroll_to = entt::null;
        }
        place_rename_field();
        place_drop_line();
        m_list->update( m_input.focus() );
    }

    // --- 行 ---

    bool hierarchy_panel::parents_changed()
    {
        for( const entt::entity e : m_moved )
        {
            if( !m_registry.valid( e ) )
            {
                continue;   // 消したもの(on_destroy が作り直しを頼む)
            }
            const auto it = m_parents.find( e );
            if( it == m_parents.end() || !( it->second == placement_of( e ) ) )
            {
                return true;
            }
        }
        return false;
    }

    hierarchy_panel::placement hierarchy_panel::placement_of( entt::entity e ) const noexcept
    {
        const scene::hierarchy* h = m_registry.try_get<scene::hierarchy>( e );
        if( h != nullptr && h->parent() != entt::null )
        {
            return { .parent = h->parent(), .previous = h->previous() };
        }
        return { .order = scene::root_order( m_registry, e ) };
    }

    void hierarchy_panel::rebuild()
    {
        m_dirty = false;
        ++m_rebuilds;
        m_rows.clear();
        m_row_index.clear();
        m_parents.clear();
        std::erase_if( m_expanded, [ this ]( entt::entity e ) { return !m_registry.valid( e ); } );

        const std::vector<entt::entity> alive = alive_sorted( m_registry );
        for( const entt::entity e : alive )
        {
            m_parents.emplace( e, placement_of( e ) );
        }
        if( m_query.empty() )
        {
            for( const entt::entity e : scene::roots( m_registry ) )
            {
                add_subtree( e, 0 );
            }
        }
        else
        {
            for( const entt::entity e : alive )
            {
                if( ascii_lower( entity_label( m_registry, e ) ).find( m_query ) != std::string::npos )
                {
                    m_row_index.emplace( e, static_cast<u32>( m_rows.size() ) );
                    m_rows.push_back( { .entity = e } );
                }
            }
        }
        m_list->set_count( static_cast<u32>( m_rows.size() ) );
        m_list->refresh_all();
        m_doc.toggle_class( m_empty, "tree-hidden", !m_rows.empty() );
        m_doc.set_text( m_empty, m_texts( m_query.empty() ? "hierarchy.empty" : "hierarchy.no_match" ) );
        if( renaming() && !m_row_index.contains( m_renaming ) )
        {
            end_rename( true );   // 行が無くなった(親を閉じた・消した)
        }
    }

    void hierarchy_panel::add_subtree( entt::entity e, u32 depth )
    {
        const scene::hierarchy* links = m_registry.try_get<scene::hierarchy>( e );
        const bool has_children = links != nullptr && links->first_child() != entt::null;
        const bool open = has_children && m_expanded.contains( e );
        m_row_index.emplace( e, static_cast<u32>( m_rows.size() ) );
        m_rows.push_back( { .entity = e, .depth = depth, .has_children = has_children, .expanded = open } );
        if( open )
        {
            scene::for_each_child( m_registry, e, [ & ]( entt::entity child ) { add_subtree( child, depth + 1 ); } );
        }
    }

    void hierarchy_panel::bind( ui::node item, u32 index )
    {
        const hierarchy_row& row = m_rows[ index ];
        const row_nodes n( m_doc, item );
        const float left = row_padding + indent * static_cast<float>( row.depth );
        if( m_doc.layout( item ).padding.left != left )
        {
            m_doc.edit_layout( item ).padding.left = left;
        }
        m_doc.toggle_class( n.arrow, "leaf", !row.has_children );
        m_doc.toggle_class( n.collapsed, "tree-hidden", row.expanded );
        m_doc.toggle_class( n.open, "tree-hidden", !row.expanded );
        m_doc.set_text( n.label, entity_label( m_registry, row.entity ) );
        m_doc.toggle_class( n.label, "tree-hidden", row.entity == m_renaming );
        const entt::entity parent = m_query.empty() ? entt::entity( entt::null ) : scene::parent_of( m_registry, row.entity );
        m_doc.toggle_class( n.detail, "tree-hidden", parent == entt::null );
        if( parent != entt::null )
        {
            m_doc.set_text( n.detail, entity_label( m_registry, parent ) );
        }
        const bool chosen = m_view != nullptr && m_view->contains( row.entity );
        m_doc.toggle_class( item, "selected", chosen );
        m_doc.toggle_class( item, "primary", chosen && m_view->size() > 1 && m_view->entity() == row.entity );
        m_doc.toggle_class( item, "drop-target", m_drop && m_drop->place == drop_place::inside && m_drop->target == row.entity );
    }

    void hierarchy_panel::refresh_entity( entt::entity e )
    {
        if( const auto row = row_of( e ) )
        {
            m_list->refresh( *row );
        }
    }

    void hierarchy_panel::reveal( entt::entity e )
    {
        for( entt::entity p = scene::parent_of( m_registry, e ); p != entt::null; p = scene::parent_of( m_registry, p ) )
        {
            set_expanded( p, true );
        }
        m_scroll_to = e;
    }

    void hierarchy_panel::select( selection& selected, entt::entity e, bool scroll )
    {
        selected.select( e );
        m_seen_revision = selected.revision();   // 自分で選んだ(見えている)
        m_anchor = e;
        if( scroll )
        {
            m_scroll_to = e;
        }
    }

    // --- メニュー ---

    void hierarchy_panel::open_menu( std::optional<entt::entity> row, glm::vec2 position, ui::input_source source )
    {
        const bool on_row = row && *row != entt::null;
        m_menu_row = row;
        std::vector<ui::menu_item> items;
        items.push_back( on_row ? ui::menu_item::action( menu_create_child, std::string( m_texts( "hierarchy.create_child" ) ) )
                                : ui::menu_item::action( menu_create, std::string( m_texts( "hierarchy.create" ) ) ) );
        if( m_assets != nullptr )
        {
            std::vector<const asset::asset_entry*> placeable;   // placeable_types の順(プレハブ、メッシュ)
            for( const std::string_view type : placeable_types )
            {
                std::ranges::copy( m_assets->list_or_empty( type ), std::back_inserter( placeable ) );
            }
            std::vector<ui::menu_item> children;
            for( std::size_t i = 0; i < placeable.size(); ++i )
            {
                children.push_back( ui::menu_item::action( menu_asset_first + static_cast<u32>( i ), placeable[ i ]->source ) );
            }
            if( children.empty() )
            {
                children.push_back( ui::menu_item::action( 0, std::string( m_texts( "hierarchy.no_placeable" ) ), {}, false ) );
            }
            items.push_back( ui::menu_item::submenu( std::string( m_texts( "hierarchy.place_asset" ) ), std::move( children ) ) );
            m_menu_assets = std::move( placeable );
        }
        items.push_back( ui::menu_item::divider() );
        if( on_row )
        {
            items.push_back( ui::menu_item::action( menu_cut, std::string( m_texts( "hierarchy.cut" ) ), "Ctrl+X" ) );
            items.push_back( ui::menu_item::action( menu_copy, std::string( m_texts( "hierarchy.copy" ) ), "Ctrl+C" ) );
        }
        items.push_back( ui::menu_item::action( menu_paste, std::string( m_texts( "hierarchy.paste" ) ), "Ctrl+V", m_clipboard != nullptr ) );
        if( on_row )
        {
            items.push_back( ui::menu_item::action( menu_paste_child, std::string( m_texts( "hierarchy.paste_child" ) ), "Ctrl+Shift+V",
                                                    m_clipboard != nullptr ) );
            items.push_back( ui::menu_item::divider() );
            items.push_back( ui::menu_item::action( menu_duplicate, std::string( m_texts( "hierarchy.duplicate" ) ), "Ctrl+D" ) );
            items.push_back( ui::menu_item::action( menu_rename, std::string( m_texts( "hierarchy.rename" ) ), "F2" ) );
            items.push_back( ui::menu_item::action( menu_delete, std::string( m_texts( "hierarchy.delete" ) ), "Delete" ) );
        }
        m_menu.open( std::move( items ), position, source );
    }

    void hierarchy_panel::handle_menu( selection& selected )
    {
        const std::optional<u32> id = m_menu.selected();
        if( !id || !m_menu_row )
        {
            return;
        }
        m_active = true;
        const entt::entity row = m_registry.valid( *m_menu_row ) ? *m_menu_row : entt::entity( entt::null );
        if( *id == menu_create || *id == menu_create_child )
        {
            const entt::entity e = create_entity( *id == menu_create_child ? row : entt::entity( entt::null ) );
            select( selected, e, true );
            begin_rename( e );
        }
        else if( *id == menu_rename && row != entt::null )
        {
            begin_rename( row );
        }
        else if( *id == menu_duplicate && row != entt::null )
        {
            if( !selected.contains( row ) )
            {
                select( selected, row );
            }
            (void)duplicate( selected );
        }
        else if( *id == menu_delete && row != entt::null )
        {
            destroy( acting( selected, row ), selected );
        }
        else if( ( *id == menu_cut || *id == menu_copy || *id == menu_paste_child ) && row != entt::null )
        {
            if( !selected.contains( row ) )
            {
                select( selected, row );
            }
            if( *id == menu_cut )
            {
                (void)cut( selected );
            }
            else if( *id == menu_copy )
            {
                (void)copy( selected );
            }
            else
            {
                (void)paste( selected, true );
            }
        }
        else if( *id == menu_paste )
        {
            if( row == entt::null )
            {
                select( selected, entt::null );   // 空いた所: ルートの最後へ
            }
            else if( !selected.contains( row ) )
            {
                select( selected, row );
            }
            (void)paste( selected, false );
        }
        else if( *id >= menu_asset_first && *id - menu_asset_first < m_menu_assets.size() )
        {
            const asset::asset_entry& entry = *m_menu_assets[ *id - menu_asset_first ];
            const std::optional<entt::entity> placed = place_asset( m_registry, m_components, entry );
            if( !placed )
            {
                log_warning( "{}", m_texts( "place.no_loader" ) );
                return;
            }
            if( row != entt::null )
            {
                (void)scene::set_parent( m_registry, *placed, row, false );
                set_expanded( row, true );
            }
            else
            {
                (void)scene::move_to_index( m_registry, *placed, ~0u );
            }
            select( selected, *placed, true );
        }
        m_menu_row.reset();
    }

    entt::entity hierarchy_panel::duplicate( selection& selected )
    {
        if( selected.empty() || !m_registry.valid( selected.entity() ) )
        {
            return entt::null;
        }
        if( renaming() )
        {
            end_rename( true );
        }
        if( selected.size() <= 1 )
        {
            const entt::entity made = duplicate_entity( m_registry, m_components, selected.entity() );
            if( made != entt::null )
            {
                reveal( made );
                select( selected, made, true );
            }
            return made;
        }
        // いくつか: 先祖を選んでいないものをそれぞれコピー、コピーしたものを選ぶ(主は、主か主の先祖をコピーしたもの)
        const std::vector<entt::entity> sources = acting( selected, entt::null );
        entt::entity primary_root = selected.entity();
        for( entt::entity p = primary_root; p != entt::null; p = scene::parent_of( m_registry, p ) )
        {
            if( std::ranges::find( sources, p ) != sources.end() )
            {
                primary_root = p;
            }
        }
        std::vector<entt::entity> copies;
        entt::entity primary = entt::null;
        for( const entt::entity source : sources )
        {
            const entt::entity made = duplicate_entity( m_registry, m_components, source );
            if( made == entt::null )
            {
                continue;
            }
            copies.push_back( made );
            reveal( made );
            if( source == primary_root )
            {
                primary = made;
            }
        }
        selected.set( copies, primary );
        m_seen_revision = selected.revision();
        m_anchor = selected.entity();
        m_scroll_to = selected.entity();
        return selected.entity();
    }

    void hierarchy_panel::destroy_selection( selection& selected )
    {
        if( !selected.empty() )
        {
            destroy( acting( selected, entt::null ), selected );
        }
    }

    bool hierarchy_panel::copy( const selection& selected )
    {
        if( selected.empty() || m_clipboard == nullptr )
        {
            return false;
        }
        const std::vector<entt::entity> roots = acting( selected, entt::null );
        m_clipboard->set_text( scene::save_entities( m_registry, m_components, roots ) );
        return true;
    }

    bool hierarchy_panel::cut( selection& selected )
    {
        if( !copy( selected ) )
        {
            return false;
        }
        destroy_selection( selected );
        return true;
    }

    bool hierarchy_panel::paste( selection& selected, bool as_child )
    {
        if( m_clipboard == nullptr )
        {
            return false;
        }
        if( renaming() )
        {
            end_rename( true );
        }
        const std::string text = m_clipboard->text();
        // 貼る所(読む前に。読んだものはしばらくルートなので)
        const entt::entity primary = m_registry.valid( selected.entity() ) ? selected.entity() : entt::entity( entt::null );
        const bool into = as_child && primary != entt::null && m_registry.all_of<scene::transform>( primary );
        const entt::entity parent = into ? primary : primary != entt::null ? scene::parent_of( m_registry, primary ) : entt::entity( entt::null );
        const entt::entity before = into || primary == entt::null
                                        ? entt::entity( entt::null )
                                        : scene::child_at( m_registry, parent, scene::sibling_index( m_registry, primary ) + 1 );
        auto loaded = scene::load_scene( text, m_registry, m_components );
        if( !loaded )
        {
            log_warning( "{}", m_texts.format( "hierarchy.paste_failed", loaded.error().message ) );
            return false;
        }
        for( const std::string& warning : loaded->warnings )
        {
            log_warning( "貼り付け: {}", warning );
        }
        std::vector<entt::entity> pasted;
        for( const entt::entity e : loaded->entities )
        {
            m_registry.remove<scene::file_id>( e );   // このシーンで保存するときに id を付け直す(元と重ならないように)
            if( scene::parent_of( m_registry, e ) == entt::null && !m_registry.all_of<scene::prefab_attachment>( e ) )
            {
                pasted.push_back( e );   // ファイルのルート
            }
        }
        for( const entt::entity e : pasted )
        {
            if( !m_registry.all_of<scene::transform>( e ) )
            {
                continue;
            }
            if( parent != entt::null || before != entt::null )
            {
                (void)scene::set_parent( m_registry, e, parent, false, before );   // 順に before の前(無ければ最後)へ
            }
            else
            {
                (void)scene::move_to_index( m_registry, e, ~0u );   // ルートの最後
            }
            reveal( e );
        }
        if( into )
        {
            set_expanded( primary, true );
        }
        selected.set( pasted, pasted.empty() ? entt::entity( entt::null ) : pasted.front() );
        m_seen_revision = selected.revision();
        m_anchor = selected.entity();
        m_scroll_to = selected.entity();
        return true;
    }

    entt::entity hierarchy_panel::create_entity( entt::entity parent )
    {
        const entt::entity e = m_registry.create();
        m_registry.emplace<scene::entity_name>( e, std::string( m_texts( "inspector.new_entity" ) ) );
        m_registry.emplace<scene::transform>( e );
        if( parent == entt::null )
        {
            (void)scene::move_to_index( m_registry, e, ~0u );   // ルートの最後(番号を使い回すと途中に入るので)
        }
        else if( scene::set_parent( m_registry, e, parent, false ) )
        {
            set_expanded( parent, true );
        }
        return e;
    }

    void hierarchy_panel::destroy( std::span<const entt::entity> entities, selection& selected )
    {
        if( renaming() )
        {
            end_rename( false );
        }
        for( const entt::entity e : entities )
        {
            scene::destroy_recursive( m_registry, e );
        }
        selected.validate( m_registry );
        m_seen_revision = selected.revision();
    }

    // --- 名前を変える ---

    void hierarchy_panel::begin_rename( entt::entity e )
    {
        if( !m_registry.valid( e ) )
        {
            return;
        }
        if( renaming() )
        {
            end_rename( true );
        }
        m_renaming = e;
        m_rename_commit.reset();
        const scene::entity_name* name = m_registry.try_get<scene::entity_name>( e );
        m_rename->set_text( name != nullptr ? std::string_view( name->value ) : std::string_view() );
        m_rename->select_all();
        m_doc.toggle_class( m_rename->box(), "tree-hidden", false );
        m_input.set_focus( m_rename->box() );
        m_scroll_to = e;
        refresh_entity( e );
    }

    void hierarchy_panel::end_rename( bool commit )
    {
        const entt::entity e = m_renaming;
        m_renaming = entt::null;
        m_rename_commit.reset();
        m_doc.toggle_class( m_rename->box(), "tree-hidden", true );
        if( m_input.focus_within( m_rename->box() ) )
        {
            m_input.blur();
        }
        if( commit && m_registry.valid( e ) )
        {
            const std::string& text = m_rename->text();
            const scene::entity_name* name = m_registry.try_get<scene::entity_name>( e );
            if( !text.empty() && ( name == nullptr || name->value != text ) )
            {
                m_registry.emplace_or_replace<scene::entity_name>( e, text );
            }
        }
        refresh_entity( e );
    }

    void hierarchy_panel::place_rename_field()
    {
        if( !renaming() )
        {
            return;
        }
        const auto row = row_of( m_renaming );
        if( !row )
        {
            return;   // 作り直しで行ができる(作ったばかり)
        }
        const float scale = std::max( m_doc.scale(), 0.01f );
        const float left = row_padding + indent * static_cast<float>( m_rows[ *row ].depth ) + arrow_size + 4.0f;
        const float width = std::max( m_doc.bounds( m_list->content() ).width() / scale - left - 6.0f, 40.0f );
        const float top = static_cast<float>( m_list->offset_of( *row ) ) + 1.0f;
        const ui::layout_style& now = m_doc.layout( m_rename->box() );
        if( now.inset.top != top || now.inset.left != left || now.width != ui::length::px( width ) )
        {
            ui::layout_style& l = m_doc.edit_layout( m_rename->box() );
            l.inset.top = top;
            l.inset.left = left;
            l.width = ui::length::px( width );
        }
    }
}
