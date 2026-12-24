#include "nui_tree_view.h"

#include "editor_theme.h"
#include "panel_helpers.h"

#include "ne/asset/asset_database.h"

#include <algorithm>
#include <utility>

namespace ne::editor
{
    namespace
    {
        constexpr std::string_view texture_type = "texture";

        constexpr std::string_view tree_style = R"nss(
.ul-palette { width: 104px; overflow: hidden auto; gap: 2px; padding: 6px 6px 8px; border-right: 1px $border; background: $bar; flex-shrink: 0; }
.ul-palette-heading { font-size: 10px; color: $text-faint; white-space: nowrap; padding: 6px 4px 2px; }
.ul-parts { gap: 2px; }
.ul-part { height: 24px; gap: 7px; padding: 0 6px; border-radius: 5px; border: 1px #00000000; cursor: pointer; draggable: true;
           transition: background 0.12s, transform 0.12s, border-color 0.12s; }
.ul-part:hover { background: $hover; border-color: $accent-40; transform: translateX(1px); }
.ul-part:pressed { transform: translateX(0px); background: $accent-14; }
.ul-part-icon { width: 14px; height: 14px; color: $text-muted; flex-shrink: 0; }
.ul-part:hover .ul-part-icon { color: $accent-text; }
.ul-part-name { font-size: 11px; color: $text-label; white-space: nowrap; }
.ul-palette.ul-disabled .ul-part { opacity: 0.4; cursor: default; draggable: false; }
.ul-palette.ul-disabled .ul-part:hover { background: #00000000; border-color: #00000000; transform: none; }
.ul-pane { padding: 4px 6px; gap: 1px; }
.ul-pane.ul-drop-root { background: $accent-14; }
.ul-row { height: 22px; padding: 0 6px 0 4px; border-radius: 4px; gap: 5px; cursor: pointer; draggable: true; border-left: 2px #00000000; }
.ul-row.ul-drop-inside { background: $accent-33; }
.ul-row.ul-drop-before { border-top: 2px $accent; }
.ul-row.ul-drop-after { border-bottom: 2px $accent; }
.ul-row:hover { background: $hover-soft; }
.ul-row.ul-selected { background: $accent-33; border-left: 2px $accent; }
.ul-guide { width: 12px; height: 22px; border-left: 1px $border; margin-left: 4px; flex-shrink: 0; }
.ul-row-icon { width: 13px; height: 13px; color: $text-muted; flex-shrink: 0; }
.ul-kind-text .ul-row-icon { color: $text-body; }
.ul-kind-image .ul-row-icon { color: $axis-y; }
.ul-kind-icon .ul-row-icon { color: $group-output; }
.ul-kind-slot .ul-row-icon { color: $warning; }
.ul-kind-custom .ul-row-icon { color: $accent-text; }
.ul-tag { font-size: 12px; color: $text-body; white-space: nowrap; }
.ul-kind-slot .ul-tag { color: $warning; }
.ul-id { height: 16px; padding: 0 5px; border-radius: 3px; background: $accent-14; font-size: 11px; color: $accent-text; white-space: nowrap; }
.ul-class { height: 16px; padding: 0 5px; border-radius: 3px; background: $hover-faint; font-size: 10px; color: $text-muted; white-space: nowrap; overflow: hidden; }
.ul-template { height: 24px; gap: 6px; padding: 0 6px; margin-top: 8px; border-top: 1px $border; }
.ul-template-icon { width: 12px; height: 12px; color: $group-output; }
.ul-template-name { font-size: 11px; color: $text-label; white-space: nowrap; }
.ul-count { height: 15px; padding: 0 5px; border-radius: 8px; background: $hover; font-size: 10px; color: $text-muted; }
.ul-row.ul-missing { border-right: 2px $error; }
.ul-row.ul-missing .ul-tag { color: $error; }
.ul-message { gap: 6px; margin: 6px; padding: 6px 8px; border-radius: 4px; border-left: 3px $warning; background: #e5c07b14; flex-shrink: 0; }
.ul-message-icon { width: 13px; height: 13px; color: $warning; flex-shrink: 0; }
.ul-message-text { font-size: 11px; color: $warning; white-space: nowrap; overflow: hidden; }
.ul-message.ul-message-link { cursor: pointer; }
.ul-message.ul-message-link:hover { background: #e5c07b26; }
.ul-ghost { position: absolute; height: 22px; gap: 5px; padding: 0 8px; border-radius: 11px; background: $accent; pointer-events: none;
            box-shadow: 0 2px 8px #00000080; }
.ul-ghost-text { font-size: 11px; color: #ffffff; white-space: nowrap; }
)nss";

        // 知らない名前のタグは名前が先頭のクラスなので、2 つ目から
        std::string shown_classes( const ui::markup_element& e )
        {
            std::string classes;
            std::string_view rest = e.classes;
            bool first = true;
            while( !rest.empty() )
            {
                const std::size_t space = rest.find( ' ' );
                const std::string_view word = rest.substr( 0, space );
                if( !word.empty() && !( first && word == e.tag ) )
                {
                    classes += ( classes.empty() ? "." : " ." ) + std::string( word );
                }
                first = false;
                rest = space == std::string_view::npos ? std::string_view() : rest.substr( space + 1 );
            }
            return classes;
        }
    }

    const nui_part* find_nui_part( std::string_view name ) noexcept
    {
        const auto it = std::ranges::find( nui_parts, name, &nui_part::name );
        return it != nui_parts.end() ? &*it : nullptr;
    }

    nui_tag_look nui_look_of( const ui::markup_element& e ) noexcept
    {
        switch( e.kind )
        {
        case ui::markup_kind::text:
        case ui::markup_kind::rich: return { "font", "text" };
        case ui::markup_kind::image: return { "image", "image" };
        case ui::markup_kind::icon: return { "sparkles", "icon" };
        case ui::markup_kind::slot: return { "grid", "slot" };
        case ui::markup_kind::widget:
        case ui::markup_kind::option:
        case ui::markup_kind::page:
        {
            // 帯と同じアイコン(帯に無い option・page は list)
            const nui_part* part = find_nui_part( e.tag );
            return { part != nullptr ? part->icon : std::string_view( "list" ), "slot" };
        }
        case ui::markup_kind::box: break;
        }
        return e.tag == "box" ? nui_tag_look{ "cube", "box" } : nui_tag_look{ "layers", "custom" };   // 知らない名前のタグ
    }

    std::string nui_part_snippet( const nui_part& part, const text_catalog& texts )
    {
        std::string snippet( part.snippet );
        if( const std::size_t at = snippet.find( "{}" ); at != std::string::npos )
        {
            snippet.replace( at, 2, nui_escape_text( texts( part.text_key ) ) );
        }
        return snippet;
    }

    nui_place nui_place_for_new( const nui_source& source, std::optional<u32> selected )
    {
        if( selected && *selected < source.elements.size() )
        {
            const nui_element& e = source.elements[ *selected ];
            if( e.container() )
            {
                return { .parent = *selected, .index = static_cast<u32>( e.children.size() ) };
            }
            nui_place after = source.place_of( *selected );
            ++after.index;
            return after;
        }
        return { .index = static_cast<u32>( source.roots.size() ) };
    }

    std::string_view nui_tree_view::style_text() noexcept { return tree_style; }

    nui_tree_view::nui_tree_view( ui::document& doc, const text_catalog& texts, ui::node parent, const ui_preview& preview )
        : m_doc( doc ), m_texts( texts ), m_preview( preview ), m_pane( parent )
    {
        // 左にウィジェットの縦の列、右に要素の木と書き間違い
        ui::layout_style body = row_layout();
        body.align_items = ui::align::stretch;
        body.flex_grow = 1.0f;
        body.flex_basis = ui::length::px( 0.0f );
        const ui::node row_node = m_doc.create( parent, "ul-body", body );
        ui::layout_style column_box;
        column_box.direction = ui::flex_direction::column;
        m_palette = m_doc.create( row_node, "ul-palette", column_box );
        for( const auto& [ group, heading ] : { std::pair{ nui_part_group::element, "ui_layout.elements" },
                                                std::pair{ nui_part_group::widget, "ui_layout.widgets" },
                                                std::pair{ nui_part_group::preset, "ui_layout.presets" } } )
        {
            m_doc.set_classes( m_doc.create_text( m_palette, std::string( m_texts( heading ) ) ), "ul-palette-heading" );
            const ui::node grid = m_doc.create( m_palette, "ul-parts", column_box );
            for( const nui_part& part_ref : nui_parts )
            {
                if( part_ref.group != group )
                {
                    continue;
                }
                const ui::node chip = m_doc.create( grid, "ul-part", row_layout() );
                m_doc.set_classes( m_doc.create_icon( chip, part_ref.icon ), "ul-part-icon" );
                m_doc.set_classes( m_doc.create_text( chip, std::string( part_ref.name ) ), "ul-part-name" );
                m_parts.emplace_back( &part_ref, chip );
            }
        }
        ui::layout_style side = column_box;
        side.flex_grow = 1.0f;
        side.flex_basis = ui::length::px( 0.0f );
        side.min_width = ui::length::px( 0.0f );
        const ui::node right = m_doc.create( row_node, "", side );
        ui::layout_style column = scroll_column();
        column.flex_grow = 1.0f;
        column.flex_basis = ui::length::px( 0.0f );
        m_tree = m_doc.create( right, "ul-pane", column );
        m_message = m_doc.create( right, "ul-message status-hidden", row_layout() );
        m_doc.set_classes( m_doc.create_icon( m_message, "warning" ), "ul-message-icon" );
        m_message_text = m_doc.create_text( m_message, "", {}, grow_layout() );
        m_doc.set_classes( m_message_text, "ul-message-text" );
        m_ghost = m_doc.create( m_doc.root(), "ul-ghost status-hidden", row_layout() );
        m_ghost_text = m_doc.create_text( m_ghost, "" );
        m_doc.set_classes( m_ghost_text, "ul-ghost-text" );
    }

    nui_tree_view::~nui_tree_view()
    {
        if( m_doc.alive( m_ghost ) )
        {
            m_doc.destroy( m_ghost );
        }
    }

    void nui_tree_view::rebuild()
    {
        m_held.reset();
        m_showing = false;
        show_ghost( std::nullopt, glm::vec2( 0.0f ) );
        m_doc.toggle_class( m_tree, "ul-drop-root", false );
        destroy_children( m_doc, m_tree );
        m_rows.clear();
        for( const u32 root : m_preview.markup().roots() )
        {
            add_rows( root, 0 );
        }
        for( const nui_template& t : m_preview.markup_source().templates )   // テンプレート(選ぶとプレビューはそのテンプレート)
        {
            const ui::node head = m_doc.create( m_tree, "ul-template", row_layout() );
            m_doc.set_classes( m_doc.create_icon( head, "copy" ), "ul-template-icon" );
            m_doc.set_classes( m_doc.create_text( head, m_texts.format( "ui_layout.template", t.name ) ), "ul-template-name" );
            m_doc.set_classes( m_doc.create_text( head, std::to_string( t.roots.size() ) ), "ul-count" );
            for( const u32 root : t.roots )
            {
                add_rows( root, 1 );
            }
        }
        show_selected( m_preview.selected() );
        m_doc.toggle_class( m_palette, "ul-disabled", !m_preview.editable() );
        for( const auto& [ element, entry_key ] : m_missing )
        {
            m_doc.toggle_class( row( element ), "ul-missing", true );
        }
        refresh_message();
    }

    // 下の帯: 書き間違い(先)か、訳の無いキー
    void nui_tree_view::refresh_message()
    {
        const std::vector<std::string> messages = m_preview.messages();
        std::string text;
        if( !messages.empty() )
        {
            text = m_texts.format( "ui_layout.errors", messages.size(), messages.front() );
        }
        else if( !m_missing.empty() )
        {
            text = m_texts.format( "ui_layout.missing_keys", m_missing.size(), m_missing.front().second );
        }
        m_message_links = messages.empty() && !m_missing.empty();
        m_doc.toggle_class( m_message, "ul-message-link", m_message_links );
        m_doc.toggle_class( m_message, "status-hidden", text.empty() );
        m_doc.set_text( m_message_text, text );
    }

    void nui_tree_view::show_missing( std::vector<std::pair<u32, std::string>> missing )
    {
        if( missing == m_missing )
        {
            return;
        }
        m_missing = std::move( missing );
        for( const row_entry& r : m_rows )
        {
            const bool marked = std::ranges::any_of( m_missing, [ & ]( const auto& m ) { return m.first == r.element; } );
            m_doc.toggle_class( r.box, "ul-missing", marked );
        }
        refresh_message();
    }

    void nui_tree_view::add_rows( u32 element, u32 depth )
    {
        if( element >= m_preview.markup().elements().size() )
        {
            return;
        }
        const ui::markup_element& e = m_preview.markup().elements()[ element ];
        const nui_tag_look look = nui_look_of( e );
        const ui::node box = m_doc.create( m_tree, "ul-row ul-kind-" + std::string( look.kind ), row_layout( 22.0f ) );
        for( u32 d = 0; d < depth; ++d )   // 入れ子の線
        {
            m_doc.create( box, "ul-guide" );
        }
        m_doc.set_classes( m_doc.create_icon( box, look.icon ), "ul-row-icon" );
        m_doc.set_classes( m_doc.create_text( box, e.tag ), "ul-tag" );
        if( !e.id.empty() )
        {
            m_doc.set_classes( m_doc.create_text( box, "#" + e.id ), "ul-id" );
        }
        if( const std::string classes = shown_classes( e ); !classes.empty() )
        {
            m_doc.set_classes( m_doc.create_text( box, classes ), "ul-class" );
        }
        m_rows.push_back( { element, box } );
        for( const u32 child : e.children )
        {
            add_rows( child, depth + 1 );
        }
    }

    void nui_tree_view::show_selected( std::optional<u32> element )
    {
        for( const row_entry& r : m_rows )
        {
            m_doc.toggle_class( r.box, "ul-selected", element && r.element == *element );
        }
    }

    ui::node nui_tree_view::row( u32 element ) const noexcept
    {
        const auto it = std::ranges::find( m_rows, element, &row_entry::element );
        return it != m_rows.end() ? it->box : ui::node{};
    }

    ui::node nui_tree_view::part( std::string_view name ) const noexcept
    {
        const auto it = std::ranges::find_if( m_parts, [ & ]( const auto& p ) { return p.first->name == name; } );
        return it != m_parts.end() ? it->second : ui::node{};
    }

    std::optional<u32> nui_tree_view::row_at( ui::node target ) const
    {
        for( const row_entry& r : m_rows )
        {
            if( m_doc.within( target, r.box ) )
            {
                return r.element;
            }
        }
        return std::nullopt;
    }

    const nui_part* nui_tree_view::part_at( ui::node target ) const
    {
        for( const auto& [ part_ref, chip ] : m_parts )
        {
            if( m_doc.within( target, chip ) )
            {
                return part_ref;
            }
        }
        return nullptr;
    }

    void nui_tree_view::note_press( const platform::input_state& raw )
    {
        if( const auto press = std::ranges::find_if( raw.pointer_events, []( const platform::pointer_event& p ) { return p.down; } );
            press != raw.pointer_events.end() )
        {
            m_active = m_doc.bounds( m_pane ).contains( press->position ) || m_doc.bounds( m_preview.canvas() ).contains( press->position );
        }
    }

    std::optional<nui_tree_action> nui_tree_view::process( const ui::interaction& input, const editor_frame& frame, bool keys )
    {
        const bool editable = m_preview.editable();
        std::optional<nui_tree_action> action;
        for( const ui::event& e : input.events() )
        {
            switch( e.type )
            {
            case ui::event_type::click:
                if( m_message_links && m_doc.within( e.target, m_message ) )
                {
                    action = nui_tree_translate{ m_missing.front().second };
                }
                else if( const nui_part* p = part_at( e.target ) )
                {
                    if( editable )
                    {
                        action = nui_tree_insert{ nui_part_snippet( *p, m_texts ), std::string( p->name ),
                                                  nui_place_for_new( m_preview.markup_source(), m_preview.selected() ) };
                    }
                }
                else if( const std::optional<u32> element = row_at( e.target ) )
                {
                    action = nui_tree_select{ *element };
                }
                break;
            case ui::event_type::context_menu:
                if( const std::optional<u32> element = row_at( e.target ); element && editable )
                {
                    action = nui_tree_menu{ *element, e.position };
                }
                break;
            case ui::event_type::drag_start:
                if( const nui_part* p = part_at( e.target ); p && editable )
                {
                    m_held = held( p );
                }
                else if( const std::optional<u32> element = row_at( e.target ); element && editable )
                {
                    m_held = held( *element );
                }
                break;
            case ui::event_type::drag_end:
                if( m_held )
                {
                    action = drop( *std::exchange( m_held, std::nullopt ), e.position );
                }
                break;
            default: break;
            }
            if( action )
            {
                show_drop( std::nullopt );
                return action;
            }
        }

        if( keys && m_active )
        {
            for( const platform::text_event& t : frame.input.text_events )
            {
                if( t.type == platform::text_event::kind::key )
                {
                    if( std::optional<nui_tree_action> pressed = key( t ) )
                    {
                        return pressed;
                    }
                }
            }
        }

        // テクスチャ: 離したら落とす
        const asset::asset_entry* texture = editable && frame.drag.asset && frame.drag.asset->type == texture_type ? frame.drag.asset : nullptr;
        if( texture != nullptr )
        {
            for( const platform::pointer_event& p : frame.raw.pointer_events )
            {
                if( !p.down && p.button == platform::mouse_button::left )
                {
                    show_drop( std::nullopt );
                    return drop( held( texture ), p.position );
                }
            }
        }
        // 持っている間は落とす所を出す
        const std::optional<held> item = m_held ? m_held : texture ? std::optional<held>( texture ) : std::nullopt;
        const std::optional<drop_spot> spot = item ? spot_at( frame.raw.cursor, *item ) : std::nullopt;
        if( spot || m_showing )
        {
            show_drop( spot );
        }
        show_ghost( m_held && !std::holds_alternative<u32>( *m_held ) ? m_held : std::nullopt, frame.raw.cursor );
        return std::nullopt;
    }

    std::optional<nui_tree_action> nui_tree_view::key( const platform::text_event& t ) const
    {
        const nui_source& source = m_preview.markup_source();
        const std::optional<u32> chosen = m_preview.selected();
        const bool plain = !t.control && !t.shift && !t.alt;
        const bool control = t.control && !t.shift && !t.alt;
        const bool editable = m_preview.editable();
        const auto row_index = [ & ]() -> std::optional<std::size_t> {
            const auto it = chosen ? std::ranges::find( m_rows, *chosen, &row_entry::element ) : m_rows.end();
            return it != m_rows.end() ? std::optional<std::size_t>( static_cast<std::size_t>( it - m_rows.begin() ) ) : std::nullopt;
        };
        const bool known = chosen && *chosen < source.elements.size();
        switch( t.pressed_key )
        {
        case platform::key::up:
        case platform::key::down:
            if( plain && !m_rows.empty() )
            {
                const std::size_t last = m_rows.size() - 1;
                const bool down = t.pressed_key == platform::key::down;
                const std::optional<std::size_t> at = row_index();
                const std::size_t next = !at ? ( down ? 0 : last ) : down ? std::min( *at + 1, last ) : ( *at > 0 ? *at - 1 : 0 );
                return nui_tree_select{ m_rows[ next ].element };
            }
            break;
        case platform::key::left:
            if( plain && known && source.elements[ *chosen ].parent )
            {
                return nui_tree_select{ *source.elements[ *chosen ].parent };
            }
            break;
        case platform::key::right:
            if( plain && known && !source.elements[ *chosen ].children.empty() )
            {
                return nui_tree_select{ source.elements[ *chosen ].children.front() };
            }
            break;
        case platform::key::delete_key:
            if( plain && known && editable )
            {
                return nui_tree_remove{ *chosen };
            }
            break;
        case platform::key::f2:
            if( plain && known && editable && !source.elements[ *chosen ].loose_text )
            {
                return nui_tree_rename{ *chosen };
            }
            break;
        case platform::key::d:
            if( control && known && editable )
            {
                return nui_tree_duplicate{ *chosen };
            }
            break;
        case platform::key::c:
        case platform::key::x:
            if( control && known && ( editable || t.pressed_key == platform::key::c ) )
            {
                return nui_tree_copy{ *chosen, t.pressed_key == platform::key::x };
            }
            break;
        case platform::key::v:
            if( control && editable )
            {
                return nui_tree_paste{ nui_place_for_new( source, chosen ) };
            }
            break;
        default: break;
        }
        return std::nullopt;
    }

    std::optional<nui_tree_view::drop_spot> nui_tree_view::spot_at( glm::vec2 point, const held& item ) const
    {
        const nui_source& source = m_preview.markup_source();
        const bool texture = std::holds_alternative<const asset::asset_entry*>( item );
        const auto onto = [ & ]( u32 element ) { return texture && source.elements[ element ].tag == "image"; };
        if( m_doc.bounds( m_tree ).contains( point ) )
        {
            for( const row_entry& r : m_rows )
            {
                const ui::rect b = m_doc.bounds( r.box );
                if( point.y < b.min.y || point.y >= b.max.y || r.element >= source.elements.size() )
                {
                    continue;
                }
                if( onto( r.element ) )
                {
                    return drop_spot{ r.element, drop_place::onto };
                }
                const float t = ( point.y - b.min.y ) / std::max( b.height(), 1.0f );
                if( source.elements[ r.element ].container() )
                {
                    return drop_spot{ r.element, t < 0.25f ? drop_place::before : t > 0.75f ? drop_place::after : drop_place::inside };
                }
                return drop_spot{ r.element, t < 0.5f ? drop_place::before : drop_place::after };
            }
            return drop_spot{};
        }
        if( m_doc.bounds( m_preview.canvas() ).contains( point ) )
        {
            const std::optional<u32> picked = m_preview.pick( point );
            if( !picked || *picked >= source.elements.size() )
            {
                return drop_spot{};
            }
            if( onto( *picked ) )
            {
                return drop_spot{ *picked, drop_place::onto };
            }
            return drop_spot{ *picked, source.elements[ *picked ].container() ? drop_place::inside : drop_place::after };
        }
        return std::nullopt;
    }

    nui_place nui_tree_view::place_of( const drop_spot& spot ) const
    {
        const nui_source& source = m_preview.markup_source();
        if( !spot.target )
        {
            return { .index = static_cast<u32>( source.roots.size() ) };
        }
        if( spot.place == drop_place::inside )
        {
            return { .parent = *spot.target, .index = static_cast<u32>( source.elements[ *spot.target ].children.size() ) };
        }
        nui_place place = source.place_of( *spot.target );   // 前・後(テンプレートの一番外ならテンプレートの中)
        place.index += spot.place == drop_place::before ? 0u : 1u;
        return place;
    }

    std::optional<nui_tree_action> nui_tree_view::drop( const held& item, glm::vec2 point ) const
    {
        const std::optional<drop_spot> spot = spot_at( point, item );
        if( !spot )
        {
            return std::nullopt;
        }
        if( const u32* element = std::get_if<u32>( &item ) )
        {
            if( spot->target == *element )
            {
                return std::nullopt;
            }
            return nui_tree_move{ *element, place_of( *spot ) };
        }
        if( const nui_part* const* part_ref = std::get_if<const nui_part*>( &item ) )
        {
            return nui_tree_insert{ nui_part_snippet( **part_ref, m_texts ), std::string( ( *part_ref )->name ), place_of( *spot ) };
        }
        const asset::asset_entry& texture = *std::get<const asset::asset_entry*>( item );
        if( spot->place == drop_place::onto )
        {
            return nui_tree_set_source{ *spot->target, texture.source };
        }
        return nui_tree_insert{ "<image src=\"" + nui_escape_attribute( texture.source ) + "\"/>", "image", place_of( *spot ) };
    }

    // ウィジェットを持っている間だけ、カーソルの右下に名前の札(行は落とす所のマークで足りる。テクスチャはアセットのパネルが出す)
    void nui_tree_view::show_ghost( const std::optional<held>& item, glm::vec2 point )
    {
        const nui_part* const* part_ref = item ? std::get_if<const nui_part*>( &*item ) : nullptr;
        m_doc.toggle_class( m_ghost, "status-hidden", part_ref == nullptr );
        if( part_ref == nullptr )
        {
            return;
        }
        if( m_doc.text( m_ghost_text ) != ( *part_ref )->name )
        {
            m_doc.set_text( m_ghost_text, std::string( ( *part_ref )->name ) );
        }
        const float scale = std::max( m_doc.scale(), 1e-6f );
        ui::layout_style& layout = m_doc.edit_layout( m_ghost );
        layout.position = ui::position::absolute;
        layout.inset.left = point.x / scale + 14.0f;
        layout.inset.top = point.y / scale + 10.0f;
    }

    void nui_tree_view::show_drop( std::optional<drop_spot> spot )
    {
        m_showing = spot.has_value();
        for( const row_entry& r : m_rows )
        {
            const bool here = spot && spot->target == r.element;
            m_doc.toggle_class( r.box, "ul-drop-before", here && spot->place == drop_place::before );
            m_doc.toggle_class( r.box, "ul-drop-after", here && spot->place == drop_place::after );
            m_doc.toggle_class( r.box, "ul-drop-inside", here && ( spot->place == drop_place::inside || spot->place == drop_place::onto ) );
        }
        m_doc.toggle_class( m_tree, "ul-drop-root", spot && !spot->target );
    }
}
