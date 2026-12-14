#include "asset_slot.h"

#include "editor_theme.h"
#include "panel_helpers.h"

#include "ne/core/utf8.h"

#include <algorithm>
#include <format>

namespace ne::editor
{
    namespace
    {
        constexpr std::string_view style = R"nss(
.as-box { height: 24px; padding: 0 4px 0 8px; gap: 5px; border-radius: 4px; background: $field; border: 1px $border; cursor: pointer; }
.as-box:hover { border-color: $accent; }
.as-box.as-missing, .as-box.as-warned { border-color: $warning; }
.as-box.as-drop-ok { border-color: #4c8dff88; }
.as-box.as-drop-hover { border-color: $accent; background: #4c8dff26; }
.as-icon { width: 12px; height: 12px; color: $text-muted; }
.as-name { font-size: 12px; color: $text-field; white-space: nowrap; overflow: hidden; }
.as-empty { color: $text-faint; }
.as-missing .as-name { color: $warning; }
.as-clear { width: 18px; height: 18px; border-radius: 4px; justify-content: center; cursor: pointer; }
.as-clear:hover { background: $hover; }
.as-clear-icon { width: 9px; height: 9px; color: $text-faint; }
.as-warning { font-size: 11px; color: $warning; white-space: nowrap; }
.as-hidden { display: none; }
)nss";

        constexpr u32 menu_empty = 1;
        constexpr u32 menu_first = 2;   // + 一覧の番号
    }

    asset_slot::asset_slot( asset_slot_desc desc )
        : m_doc( desc.doc ),
          m_input( desc.input ),
          m_type( std::move( desc.type ) ),
          m_empty_text( std::move( desc.empty_text ) ),
          m_missing_text( std::move( desc.missing_text ) ),
          m_fallback_note( std::move( desc.fallback_note ) ),
          m_assets( desc.assets ),
          m_pickable( desc.pickable && !m_type.empty() ),
          m_menu( desc.root )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_asset_slot.nss", style );
        ui::layout_style box_style = row_layout( 24.0f );
        box_style.flex_grow = 1.0f;
        box_style.min_width = ui::length::px( 0.0f );
        m_box = m_doc.create( desc.parent, "as-box", box_style );
        if( !desc.icon.empty() )
        {
            m_doc.set_classes( m_doc.create_icon( m_box, desc.icon, fixed_size( 12.0f ) ), "as-icon" );
        }
        m_name = m_doc.create_text( m_box, "", {}, grow_layout() );
        m_doc.set_classes( m_name, "as-name" );
        m_clear = m_doc.create( m_box, "as-clear", square_layout( 18.0f ) );
        m_doc.set_classes( m_doc.create_icon( m_clear, "x", fixed_size( 9.0f ) ), "as-clear-icon" );
        m_warning = m_doc.create_text( desc.parent, "" );
        m_doc.set_classes( m_warning, "as-warning as-hidden" );
        show( {} );
    }

    asset_slot::~asset_slot()
    {
        m_menu.close();
    }

    std::string asset_slot::name_of( const guid& id ) const
    {
        const asset::asset_entry* entry = m_assets != nullptr ? m_assets->find_or_null( id ) : nullptr;
        return entry != nullptr      ? path_to_utf8( utf8_to_path( entry->source ).filename() )
               : m_assets != nullptr ? std::format( "{}({})", id.to_string(), m_missing_text )
                                     : id.to_string();
    }

    std::string asset_slot::empty_label() const
    {
        return m_fallback.valid() ? std::format( "{}({})", name_of( m_fallback ), m_fallback_note ) : m_empty_text;
    }

    void asset_slot::set_fallback( const guid& id )
    {
        if( id != m_fallback )
        {
            m_fallback = id;
            const std::string note = m_note;   // show() が m_note を書き換える
            show( m_shown, note );
        }
    }

    void asset_slot::show( const guid& id, std::string_view note )
    {
        m_shown = id;
        m_note = note;
        m_missing = id.valid() && m_assets != nullptr && m_assets->find_or_null( id ) == nullptr;
        std::string label = id.valid() ? name_of( id ) : empty_label();
        if( id.valid() && !note.empty() )
        {
            label += std::format( "({})", note );
        }
        if( m_doc.text( m_name ) != label )
        {
            m_doc.set_text( m_name, label );
        }
        m_doc.toggle_class( m_name, "as-empty", !id.valid() );
        m_doc.toggle_class( m_box, "as-missing", m_missing );
        m_doc.toggle_class( m_clear, "as-hidden", !id.valid() );
    }

    void asset_slot::set_warning( std::string_view text )
    {
        if( m_doc.text( m_warning ) != text )
        {
            m_doc.set_text( m_warning, text );
        }
        m_doc.toggle_class( m_warning, "as-hidden", text.empty() );
        m_doc.toggle_class( m_box, "as-warned", !text.empty() );
    }

    void asset_slot::open_menu()
    {
        m_menu_ids.clear();
        std::vector<ui::menu_item> items{ ui::menu_item::check( menu_empty, empty_label(), !m_shown.valid() ) };
        const std::vector<const asset::asset_entry*> entries = m_assets != nullptr ? m_assets->list_or_empty( m_type ) : std::vector<const asset::asset_entry*>{};
        if( !entries.empty() )
        {
            items.push_back( ui::menu_item::divider() );
        }
        for( const asset::asset_entry* entry : entries )
        {
            items.push_back( ui::menu_item::check( menu_first + static_cast<u32>( m_menu_ids.size() ), entry->source, entry->id == m_shown ) );
            m_menu_ids.push_back( entry->id );
        }
        const ui::rect r = m_doc.bounds( m_box );
        m_menu.open( std::move( items ), glm::vec2( r.min.x, r.max.y ), ui::input_source::pointer );
    }

    void asset_slot::process()
    {
        m_changed.reset();
        m_menu.process();
        if( const std::optional<u32> chosen = m_menu.selected() )
        {
            if( *chosen == menu_empty )
            {
                m_changed = guid{};
            }
            else if( *chosen >= menu_first && *chosen - menu_first < m_menu_ids.size() )
            {
                m_changed = m_menu_ids[ *chosen - menu_first ];
            }
        }
        if( m_input.clicked( m_clear ) )
        {
            m_changed = guid{};
        }
        else if( m_input.clicked( m_box ) && m_pickable )
        {
            open_menu();
        }
        ignore_same();
    }

    void asset_slot::process( const editor_frame& frame )
    {
        process();
        const bool ok = accepts( frame.drag );
        (void)mark_drop( ok, frame.raw.cursor );
        if( ok && std::ranges::any_of( frame.raw.pointer_events, [ this ]( const platform::pointer_event& p ) {
                return !p.down && p.button == platform::mouse_button::left && m_doc.bounds( m_box ).contains( p.position );
            } ) )
        {
            m_changed = frame.drag.asset->id;
            ignore_same();
        }
    }

    bool asset_slot::accepts( const drag_payload& drag ) const noexcept
    {
        return m_pickable && drag.asset != nullptr && drag.asset->type == m_type;
    }

    bool asset_slot::mark_drop( bool ok, glm::vec2 cursor )
    {
        const bool hover = ok && m_doc.displayed( m_box ) && m_doc.bounds( m_box ).contains( cursor );
        m_doc.toggle_class( m_box, "as-drop-ok", ok );
        m_doc.toggle_class( m_box, "as-drop-hover", hover );
        return hover;
    }

    void asset_slot::ignore_same()
    {
        if( m_changed && *m_changed == m_shown )
        {
            m_changed.reset();
        }
    }
}
