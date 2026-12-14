#include "console_panel.h"

#include "editor_theme.h"
#include "panel_helpers.h"

#include "log_buffer.h"

#include <algorithm>
#include <format>
#include <string_view>

namespace ne::editor
{
    namespace
    {
        constexpr float row_height = 20.0f;   // 論理ピクセル
        constexpr std::array<log_level, 3> chip_levels{ log_level::info, log_level::warning, log_level::error };
        constexpr std::array<std::string_view, 3> level_icons{ "info", "warning", "error" };
        constexpr std::array<std::string_view, 3> level_classes{ "info", "warning", "error" };

        constexpr std::string_view style = R"nss(
.console-bar { gap: 4px; padding: 5px 6px; }
.console-chip { padding: 0 7px; border-radius: 5px; cursor: pointer; gap: 4px; color: $text-body; }
.console-chip:hover { background: $hover; }
.console-chip.off { color: $text-off; }
.console-chip.info .console-icon { color: $accent-text; }
.console-chip.warning .console-icon { color: $warning; }
.console-chip.error .console-icon { color: $error; }
.console-chip.off .console-icon { color: $text-off; }
.console-count { font-size: 12px; }
.console-toggle { padding: 0 8px; border-radius: 5px; cursor: pointer; font-size: 12px; color: $text-muted; }
.console-toggle:hover { background: $hover; }
.console-toggle.on { background: $accent-33; color: $text; }
.console-toggle-text { font-size: 12px; white-space: nowrap; }
.console-button { border-radius: 5px; cursor: pointer; color: $text-body; }
.console-button:hover { background: $hover; }
.console-button:pressed { background: $hover-soft; }
.console-field { padding: 0 8px; border-radius: 5px; background: $field; border: 1px $border; }
.console-field:focus { border-color: $accent; }
.console-row { padding: 0 8px; gap: 6px; cursor: pointer; }
.console-row:hover { background: $hover-faint; }
.console-row.selected { background: $accent-40; }
.console-row .console-icon { color: $accent-text; }
.console-row.warning .console-icon { color: $warning; }
.console-row.error .console-icon { color: $error; }
.console-time { font-size: 12px; color: $text-faint; white-space: nowrap; }
.console-message { font-size: 12px; color: $text-field; white-space: nowrap; }
.console-row.warning .console-message { color: $warning; }
.console-row.error .console-message { color: #ef8a90; }
.console-repeat { font-size: 11px; color: $text-body; padding: 0 5px; border-radius: 8px; background: #ffffff1a; white-space: nowrap; }
.console-empty { font-size: 12px; color: $text-faint; padding: 8px 10px; }
.console-detail { padding: 6px 10px; background: $field; }
.console-detail-text { font-size: 12px; color: $text-field; }
.console-hidden { display: none; }
)nss";


        std::string_view level_name( log_level level ) noexcept
        {
            switch( level )
            {
            case log_level::trace: return "trace";
            case log_level::info: return "info";
            case log_level::warning: return "warning";
            case log_level::error: return "error";
            }
            return "info";
        }

        std::string_view first_line( std::string_view text ) noexcept
        {
            const std::size_t end = text.find_first_of( "\r\n" );
            return end == std::string_view::npos ? text : text.substr( 0, end );
        }

    }

    std::size_t console_panel::slot( log_level level ) noexcept
    {
        switch( level )
        {
        case log_level::warning: return 1;
        case log_level::error: return 2;
        case log_level::trace:
        case log_level::info: break;
        }
        return 0;
    }

    std::string console_panel::line_of( const log_entry& entry )
    {
        std::string line = std::format( "{} [{}] {}", entry.time, level_name( entry.level ), entry.text );
        if( entry.count > 1 )
        {
            line += std::format( " (×{})", entry.count );
        }
        return line;
    }

    console_panel::console_panel( const console_context& context )
        : m_doc( context.doc ),
          m_input( context.input ),
          m_texts( context.texts ),
          m_log( context.log ),
          m_clipboard( context.clipboard ),
          m_content( context.content )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_console.nss", style );
        ui::layout_style& column = m_doc.edit_layout( m_content );
        column.direction = ui::flex_direction::column;

        // 上のフィールド: [情報][警告][エラー] [検索 ……] [再生で消す] [コピー][クリア]
        ui::layout_style bar = row_layout( 34.0f );
        const ui::node top = m_doc.create( m_content, "console-bar", bar );
        ui::layout_style icon;
        icon.width = ui::length::px( 13.0f );
        icon.height = ui::length::px( 13.0f );
        for( std::size_t i = 0; i < chip_levels.size(); ++i )
        {
            chip_nodes& c = m_chips[ i ];
            c.box = m_doc.create( top, "console-chip", row_layout( 24.0f ) );
            m_doc.add_class( c.box, level_classes[ i ] );
            m_doc.set_classes( m_doc.create_icon( c.box, level_icons[ i ], icon ), "console-icon" );
            c.count = m_doc.create_text( c.box, "0" );
            m_doc.set_classes( c.count, "console-count" );
        }
        ui::layout_style field;
        field.flex_grow = 1.0f;
        field.min_width = ui::length::px( 0.0f );
        field.height = ui::length::px( 24.0f );
        field.margin.left = 4.0f;
        m_search = std::make_unique<ui::text_field>( m_doc, m_input, top, editor_field_options( 12.0f, m_clipboard, m_texts( "console.search" ) ), field );
        m_doc.add_class( m_search->box(), "console-field" );
        m_play_toggle = m_doc.create( top, "console-toggle", row_layout( 24.0f ) );
        m_doc.set_classes( m_doc.create_text( m_play_toggle, m_texts( "console.clear_on_play" ) ), "console-toggle-text" );
        ui::layout_style button_icon;
        button_icon.width = ui::length::px( 14.0f );
        button_icon.height = ui::length::px( 14.0f );
        m_copy = m_doc.create( top, "console-button", square_layout( 24.0f ) );
        m_doc.create_icon( m_copy, "copy", button_icon );
        m_clear = m_doc.create( top, "console-button", square_layout( 24.0f ) );
        m_doc.create_icon( m_clear, "trash", button_icon );

        // 行
        ui::layout_style tree;
        tree.direction = ui::flex_direction::column;
        tree.flex_grow = 1.0f;
        tree.flex_basis = ui::length::px( 0.0f );
        tree.min_height = ui::length::px( 0.0f );
        tree.overflow = ui::overflow::scroll;
        tree.scrollbar_gutter = true;   // 選んだ行の背景をスクロールバーと重ねない
        m_scroll = m_doc.create( m_content, "console-list", tree );
        m_empty = m_doc.create_text( m_scroll, m_texts( "console.empty" ) );
        m_doc.set_classes( m_empty, "console-empty" );
        m_list = std::make_unique<ui::virtual_list>(
            m_doc, m_scroll,
            ui::virtual_list_options{ .estimated_height = row_height, .overscan = 120.0f, .item_classes = "console-row", .stick_to_bottom = true },
            []( ui::document& doc, ui::node item ) {
                ui::layout_style& row = doc.edit_layout( item );
                row.direction = ui::flex_direction::row;
                row.align_items = ui::align::center;
                row.height = ui::length::px( row_height );
                row.gap = glm::vec2( 6.0f );
                ui::layout_style glyph;
                glyph.width = ui::length::px( 12.0f );
                glyph.height = ui::length::px( 12.0f );
                glyph.flex_shrink = 0.0f;
                for( std::size_t i = 0; i < level_icons.size(); ++i )
                {
                    doc.set_classes( doc.create_icon( item, level_icons[ i ], glyph ), i == 0 ? "console-icon" : "console-icon console-hidden" );
                }
                ui::layout_style fixed;
                fixed.flex_shrink = 0.0f;
                doc.set_classes( doc.create_text( item, "", {}, fixed ), "console-time" );
                ui::layout_style shrink;
                shrink.flex_shrink = 1.0f;
                shrink.flex_grow = 1.0f;
                shrink.min_width = ui::length::px( 0.0f );
                doc.set_classes( doc.create_text( item, "", {}, shrink ), "console-message" );
                doc.set_classes( doc.create_text( item, "", {}, fixed ), "console-repeat console-hidden" );
            },
            [ this ]( ui::document&, ui::node item, u32 index ) { bind( item, index ); }, &m_input );

        // 選んだ行の全文
        ui::layout_style detail_layout;
        detail_layout.direction = ui::flex_direction::column;
        detail_layout.height = ui::length::px( 84.0f );
        detail_layout.flex_shrink = 0.0f;
        detail_layout.overflow = ui::overflow::scroll;
        m_detail = m_doc.create( m_content, "console-detail", detail_layout );
        m_doc.add_class( m_detail, "console-hidden" );
        m_detail_text = m_doc.create_text( m_detail, "" );
        m_doc.set_classes( m_detail_text, "console-detail-text" );

        refilter();
        update_chips();
    }

    console_panel::~console_panel()
    {
        m_list.reset();
        m_search.reset();
    }

    bool console_panel::typing() const noexcept
    {
        return m_search->focused();
    }

    // --- 行 ---

    bool console_panel::matches( const log_entry& entry ) const
    {
        return m_show[ slot( entry.level ) ] && ( m_query.empty() || ascii_lower( entry.text ).find( m_query ) != std::string::npos );
    }

    void console_panel::refilter()
    {
        m_visible.clear();
        for( u64 serial = m_log.first_serial(); serial < m_log.end_serial(); ++serial )
        {
            if( matches( *m_log.find( serial ) ) )
            {
                m_visible.push_back( serial );
            }
        }
        if( m_selected && !std::ranges::binary_search( m_visible, *m_selected ) )
        {
            select( std::nullopt );
        }
        m_list->set_count( static_cast<u32>( m_visible.size() ) );
        m_list->refresh_all();
        m_doc.toggle_class( m_empty, "console-hidden", !m_visible.empty() );
    }

    void console_panel::apply_changes()
    {
        const log_changes changes = m_log.update();
        if( !changes.any() )
        {
            return;
        }
        if( changes.cleared )
        {
            refilter();
            m_list->scroll_to_bottom();
            update_chips();
            return;
        }
        // 足したもの(捨てたものより後ろ)
        const u64 begin = std::max( m_log.end_serial() - changes.added, m_log.first_serial() );
        u32 appended = 0;
        for( u64 serial = begin; serial < m_log.end_serial(); ++serial )
        {
            if( matches( *m_log.find( serial ) ) )
            {
                m_visible.push_back( serial );
                ++appended;
            }
        }
        if( appended > 0 )
        {
            m_list->append( appended );
        }
        // 捨てたもの(前から)
        const auto kept = std::ranges::lower_bound( m_visible, m_log.first_serial() );
        const u32 dropped = static_cast<u32>( kept - m_visible.begin() );
        if( dropped > 0 )
        {
            m_visible.erase( m_visible.begin(), kept );
            m_list->remove_front( dropped );
        }
        if( m_selected && *m_selected < m_log.first_serial() )
        {
            select( std::nullopt );
        }
        if( changes.merged )
        {
            const u64 merged = m_log.end_serial() - changes.added - 1;   // 前からあった最後の項目(まとめた数と時刻が変わった)
            refresh_serial( merged );
            if( m_selected && *m_selected == merged )
            {
                select( m_selected );   // 全文のフィールドも
            }
        }
        m_doc.toggle_class( m_empty, "console-hidden", !m_visible.empty() );
        update_chips();
    }

    void console_panel::bind( ui::node item, u32 index )
    {
        const log_entry* entry = index < m_visible.size() ? m_log.find( m_visible[ index ] ) : nullptr;
        if( entry == nullptr )
        {
            return;
        }
        const std::size_t level = slot( entry->level );
        ui::node n = m_doc.first_child( item );
        for( std::size_t i = 0; i < level_icons.size(); ++i, n = m_doc.next_sibling( n ) )
        {
            m_doc.toggle_class( n, "console-hidden", i != level );
        }
        const ui::node time = n;
        const ui::node message = m_doc.next_sibling( time );
        const ui::node repeat = m_doc.next_sibling( message );
        m_doc.set_text( time, entry->time );
        m_doc.set_text( message, first_line( entry->text ) );
        m_doc.toggle_class( repeat, "console-hidden", entry->count <= 1 );
        if( entry->count > 1 )
        {
            m_doc.set_text( repeat, std::format( "×{}", entry->count ) );
        }
        for( std::size_t i = 1; i < level_classes.size(); ++i )
        {
            m_doc.toggle_class( item, level_classes[ i ], i == level );
        }
        m_doc.toggle_class( item, "selected", m_selected && *m_selected == m_visible[ index ] );
    }

    void console_panel::refresh_serial( u64 serial )
    {
        const auto it = std::ranges::lower_bound( m_visible, serial );
        if( it != m_visible.end() && *it == serial )
        {
            m_list->refresh( static_cast<u32>( it - m_visible.begin() ) );
        }
    }

    void console_panel::select( std::optional<u64> serial )
    {
        const std::optional<u64> before = m_selected;
        m_selected = serial;
        if( before )
        {
            refresh_serial( *before );
        }
        const log_entry* entry = serial ? m_log.find( *serial ) : nullptr;
        if( entry == nullptr )
        {
            m_selected.reset();
        }
        else
        {
            refresh_serial( *serial );
            m_doc.set_text( m_detail_text, line_of( *entry ) );
        }
        m_doc.toggle_class( m_detail, "console-hidden", entry == nullptr );
    }

    void console_panel::update_chips()
    {
        for( std::size_t i = 0; i < m_chips.size(); ++i )
        {
            chip_nodes& c = m_chips[ i ];
            const u64 count = m_log.total( chip_levels[ i ] );
            if( count != c.shown_count )
            {
                c.shown_count = count;
                m_doc.set_text( c.count, std::format( "{}", count ) );
            }
            m_doc.toggle_class( c.box, "off", !m_show[ i ] );
        }
        m_doc.toggle_class( m_play_toggle, "on", m_clear_on_play );
    }

    std::string console_panel::visible_text() const
    {
        std::string out;
        for( const u64 serial : m_visible )
        {
            if( const log_entry* entry = m_log.find( serial ) )
            {
                out += line_of( *entry );
                out += '\n';
            }
        }
        return out;
    }

    void console_panel::copy( const std::string& text )
    {
        if( m_clipboard != nullptr && !text.empty() )
        {
            m_clipboard->set_text( text );
        }
    }

    void console_panel::show_only( log_level level )
    {
        for( std::size_t i = 0; i < m_show.size(); ++i )
        {
            m_show[ i ] = i == slot( level );
        }
        m_search->set_text( "" );
        m_query.clear();
        refilter();
        m_list->scroll_to_bottom();
        update_chips();
    }

    // --- 1 フレーム ---

    void console_panel::process( const editor_frame& frame )
    {
        const platform::input_state& raw = frame.raw;
        const platform::input_state& input = frame.input;
        const auto press = std::ranges::find_if( raw.pointer_events, []( const platform::pointer_event& p ) { return p.down; } );
        if( press != raw.pointer_events.end() )
        {
            m_active = m_doc.bounds( m_content ).contains( press->position );
        }
        apply_changes();
        m_search->process();
        if( m_search->changed() )
        {
            m_query = ascii_lower( m_search->text() );
            refilter();
        }
        handle_events();
        handle_keys( input );
        m_list->update( m_input.focus() );
    }

    void console_panel::handle_events()
    {
        for( std::size_t i = 0; i < m_chips.size(); ++i )
        {
            if( m_input.clicked( m_chips[ i ].box ) )
            {
                m_show[ i ] = !m_show[ i ];
                refilter();
                update_chips();
            }
        }
        if( m_input.clicked( m_play_toggle ) )
        {
            m_clear_on_play = !m_clear_on_play;
            update_chips();
        }
        if( m_input.clicked( m_copy ) )
        {
            copy( visible_text() );
        }
        if( m_input.clicked( m_clear ) )
        {
            m_log.clear();
            select( std::nullopt );
            apply_changes();
        }
        for( const ui::event& e : m_input.events() )
        {
            if( e.type != ui::event_type::click || m_input.handled( e ) || !m_doc.within( e.target, m_scroll ) )
            {
                continue;
            }
            const u32 index = m_list->index_of( e.target );
            select( index != ui::no_item && index < m_visible.size() ? std::optional<u64>( m_visible[ index ] ) : std::nullopt );
        }
    }

    void console_panel::handle_keys( const platform::input_state& input )
    {
        if( !m_active || typing() )
        {
            return;
        }
        for( const platform::text_event& t : input.text_events )
        {
            if( t.type == platform::text_event::kind::key && t.pressed_key == platform::key::c && t.control && m_selected )
            {
                if( const log_entry* entry = m_log.find( *m_selected ) )
                {
                    copy( line_of( *entry ) );
                }
            }
        }
    }
}
