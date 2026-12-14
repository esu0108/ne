#include "input_document.h"

#include "editor_theme.h"
#include "panel_helpers.h"

#include "ne/core/utf8.h"
#include "ne/platform/platform.h"
#include "ne/ui/style_sheet.h"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

namespace ne::editor
{
    namespace
    {
        constexpr std::string_view style = R"nss(
.in-pane { padding: 4px 6px; gap: 2px; }
.in-row { height: 24px; padding: 0 6px; border-radius: 4px; gap: 6px; cursor: pointer; }
.in-row:hover { background: $hover-soft; }
.in-row.in-selected { background: $accent-33; }
.in-name { font-size: 12px; color: $text-body; white-space: nowrap; overflow: hidden; }
.in-count { font-size: 10px; color: $text-faint; white-space: nowrap; }
.in-pending .in-name { color: $text-faint; }
.in-field { height: 24px; border-radius: 4px; background: $field; border: 1px $border; padding: 0 6px; }
.in-heading { height: 22px; padding: 8px 2px 2px; font-size: 11px; color: $text-faint; white-space: nowrap; }
.in-binding { height: 26px; gap: 4px; }
.in-binding.in-invalid .in-field { border: 1px $warning; }
.in-button { height: 24px; padding: 0 8px; border-radius: 4px; font-size: 11px; color: $text-label; background: $hover-soft; cursor: pointer;
             white-space: nowrap; justify-content: center; }
.in-button:hover { background: $hover; }
.in-button.in-waiting { background: $accent-33; color: $accent-text; }
.in-remove { width: 20px; height: 20px; border-radius: 4px; justify-content: center; cursor: pointer; }
.in-remove:hover { background: $hover; }
.in-remove-icon { width: 10px; height: 10px; color: $text-faint; }
.in-message { font-size: 10px; color: $warning; padding: 0 2px; white-space: nowrap; overflow: hidden; }
.in-live { font-size: 11px; color: $text-body; padding: 8px 2px; white-space: nowrap; }
.in-note { font-size: 11px; color: $text-faint; padding: 8px; }
)nss";

        constexpr u32 menu_rename = 1;
        constexpr u32 menu_remove = 2;
        constexpr u32 menu_direction = 10;   // + directions の番号
        constexpr std::array<std::string_view, 6> directions = { "", "+x", "-x", "+y", "-y", "-" };

        std::unique_ptr<ui::text_field> make_field( ui::document& doc, ui::interaction& input, ui::clipboard* board, ui::node parent, std::string_view placeholder,
                                                    const ui::layout_style& layout )
        {
            auto field = std::make_unique<ui::text_field>( doc, input, parent, editor_field_options( 12.0f, board, placeholder ), layout );
            doc.add_class( field->box(), "in-field" );
            return field;
        }
    }

    std::string_view input_document::style_text() noexcept { return style; }

    input_document::input_document( input_document_desc desc )
        : text_file_document( std::move( desc.file ) ), m_doc( desc.host.doc ), m_input( desc.host.input ), m_texts( desc.host.texts ), m_clipboard( desc.host.clipboard ),
          m_panels{ desc.panel },
          m_split( desc.host.doc, desc.host.input, desc.host.view, { .panes = { { .size = 220.0f, .min = 140.0f }, { .min = 260.0f, .grow = true } } } ),
          m_menu( desc.host.root )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_input_document.nss", style );

        ui::layout_style& left = m_doc.edit_layout( m_split.pane( 0 ) );
        left.direction = ui::flex_direction::column;
        ui::layout_style column = scroll_column();
        column.flex_grow = 1.0f;
        column.flex_basis = ui::length::px( 0.0f );
        m_list = m_doc.create( m_split.pane( 0 ), "in-pane", column );
        const ui::node bottom = m_doc.create( m_split.pane( 0 ), "in-pane", column_layout() );
        m_new_action = make_field( m_doc, m_input, m_clipboard, bottom, m_texts( "input.new_action" ), row_layout( 24.0f ) );

        ui::layout_style& right = m_doc.edit_layout( m_split.pane( 1 ) );
        right.direction = ui::flex_direction::column;
        m_detail = m_doc.create( m_split.pane( 1 ), "in-pane", column );

        open();
        const std::vector<std::string> names = actions();
        select( names.empty() ? std::string_view() : std::string_view( names.front() ) );
    }

    input_document::~input_document()
    {
        m_rows.clear();
        m_name.reset();
        m_add.reset();
        m_new_action.reset();
    }

    std::string input_document::file_name() const { return m_texts.format( "document.input", title() ); }

    std::string input_document::status() const
    {
        const auto invalid = std::ranges::count_if( m_source.lines, []( const ninput_line& l ) { return !l.valid; } );
        return m_texts.format( "input.status", m_source.actions().size(), m_source.lines.size(), invalid );
    }

    bool input_document::typing() const
    {
        const auto focused = []( const std::unique_ptr<ui::text_field>& f ) { return f && f->focused(); };
        return m_capturing || focused( m_new_action ) || focused( m_name ) || focused( m_add ) ||
               std::ranges::any_of( m_rows, [ & ]( const row_entry& r ) { return focused( r.source ) || focused( r.scale ); } );
    }

    void input_document::text_changed()
    {
        m_source = ninput_source::parse( text() );
        m_live.set_bindings( platform::parse_input_map( text() ).bindings );
        std::erase_if( m_pending, [ & ]( const std::string& a ) { return !m_source.lines_of( a ).empty(); } );
        rebuild_list();
        m_detail_dirty = true;
    }

    std::vector<std::string> input_document::actions() const
    {
        std::vector<std::string> out = m_source.actions();
        for( const std::string& a : m_pending )
        {
            if( std::ranges::find( out, a ) == out.end() )
            {
                out.push_back( a );
            }
        }
        return out;
    }

    void input_document::select( std::string_view action )
    {
        m_selected = std::string( action );
        m_capturing = false;
        for( const auto& [ name, row ] : m_action_rows )
        {
            m_doc.toggle_class( row, "in-selected", name == m_selected );
        }
        m_detail_dirty = true;
    }

    ui::node input_document::action_row( std::string_view action ) const noexcept
    {
        for( const auto& [ name, row ] : m_action_rows )
        {
            if( name == action )
            {
                return row;
            }
        }
        return {};
    }

    // --- 直す ---

    void input_document::add_binding( std::string_view input )
    {
        if( m_selected.empty() || input.empty() )
        {
            return;
        }
        change( ninput_add( text(), m_source, m_selected, input ), m_texts.format( "undo.input_add", input ) );
    }

    void input_document::rename( std::string_view from, std::string_view to )
    {
        if( from == to || to.empty() || to.find_first_of( " \t#" ) != std::string_view::npos )
        {
            return;
        }
        if( const auto pending = std::ranges::find( m_pending, from ); pending != m_pending.end() )
        {
            *pending = std::string( to );
            rebuild_list();
        }
        else
        {
            change( ninput_rename( text(), m_source, from, to ), m_texts( "undo.input_rename" ) );
        }
        if( m_selected == from )
        {
            select( to );
        }
    }

    void input_document::remove_action( std::string_view action )
    {
        if( std::erase( m_pending, std::string( action ) ) == 0 )
        {
            change( ninput_remove_action( text(), m_source, action ), m_texts.format( "undo.input_remove_action", action ) );
        }
        else
        {
            rebuild_list();
        }
        if( m_selected == action )
        {
            const std::vector<std::string> names = actions();
            select( names.empty() ? std::string_view() : std::string_view( names.front() ) );
        }
    }

    // --- 作る ---

    void input_document::rebuild_list()
    {
        destroy_children( m_doc, m_list );
        m_action_rows.clear();
        for( const std::string& name : actions() )
        {
            const std::size_t count = m_source.lines_of( name ).size();
            const ui::node row = m_doc.create( m_list, count == 0 ? "in-row in-pending" : "in-row", row_layout( 24.0f ) );
            m_doc.toggle_class( row, "in-selected", name == m_selected );
            m_doc.set_classes( m_doc.create_text( row, name, {}, grow_layout() ), "in-name" );
            m_doc.set_classes( m_doc.create_text( row, std::format( "{}", count ) ), "in-count" );
            m_action_rows.emplace_back( name, row );
        }
    }

    void input_document::rebuild_detail()
    {
        m_detail_dirty = false;
        m_rows.clear();
        m_name.reset();
        m_add.reset();
        destroy_children( m_doc, m_detail );
        m_capture = {};
        m_live_text = {};
        if( m_selected.empty() )
        {
            m_doc.set_classes( m_doc.create_text( m_detail, m_texts( "input.no_selection" ) ), "in-note" );
            return;
        }
        m_name = make_field( m_doc, m_input, m_clipboard, m_detail, m_texts( "input.name" ), row_layout( 24.0f ) );
        m_name->set_text( m_selected );
        m_name_original = m_selected;
        m_name_commit.reset();

        m_doc.set_classes( m_doc.create_text( m_detail, m_texts( "input.bindings" ) ), "in-heading" );
        for( const u32 index : m_source.lines_of( m_selected ) )
        {
            const ninput_line& l = m_source.lines[ index ];
            row_entry r;
            r.line = index;
            r.box = m_doc.create( m_detail, l.valid ? "in-binding" : "in-binding in-invalid", row_layout( 26.0f ) );
            r.source = make_field( m_doc, m_input, m_clipboard, r.box, "key.space", grow_layout() );
            r.source->set_text( l.source );
            r.source_original = l.source;
            r.direction = m_doc.create( r.box, "in-button", row_layout( 24.0f ) );
            m_doc.create_text( r.direction, l.direction.empty() ? std::string( m_texts( "input.direction" ) ) : l.direction );
            ui::layout_style narrow = row_layout( 24.0f );
            narrow.width = ui::length::px( 64.0f );
            r.scale = make_field( m_doc, m_input, m_clipboard, r.box, "scale", narrow );
            r.scale->set_text( l.scale );
            r.scale_original = l.scale;
            r.remove = m_doc.create( r.box, "in-remove", square_layout( 20.0f ) );
            m_doc.set_classes( m_doc.create_icon( r.remove, "x", fixed_size( 10.0f ) ), "in-remove-icon" );
            m_rows.push_back( std::move( r ) );
            if( !l.valid )
            {
                m_doc.set_classes( m_doc.create_text( m_detail, l.message ), "in-message" );
            }
        }

        const ui::node tools = m_doc.create( m_detail, "in-binding", row_layout( 26.0f ) );
        m_capture = m_doc.create( tools, m_capturing ? "in-button in-waiting" : "in-button", row_layout( 24.0f ) );
        m_doc.create_text( m_capture, m_texts( m_capturing ? "input.capturing" : "input.capture" ) );
        m_add = make_field( m_doc, m_input, m_clipboard, tools, m_texts( "input.add_placeholder" ), grow_layout() );
        m_live_text = m_doc.create_text( m_detail, m_texts( "input.live_idle" ) );
        m_doc.set_classes( m_live_text, "in-live" );
    }

    // --- 毎フレーム ---

    void input_document::update( float delta_time )
    {
        text_file_document::update( delta_time );
        if( m_detail_dirty && !typing() )
        {
            rebuild_detail();
        }
    }

    void input_document::process( const editor_frame& frame )
    {
        m_split.process();   // 列の境目のドラッグ
        m_menu.process();
        handle_menu();
        if( m_capturing )
        {
            process_capture( frame );
            refresh_live( frame );
            return;
        }
        if( process_fields() )
        {
            // 決めたフィールドにフォーカスがあっても作り直す(書いて足すフィールドは続けて書けるように戻す)
            const bool refocus_add = std::exchange( m_refocus_add, false );
            rebuild_detail();
            if( refocus_add && m_add )
            {
                m_input.set_focus( m_add->box() );
            }
            refresh_live( frame );
            return;   // このフレームのイベントの要素は消えている
        }
        for( const ui::event& e : m_input.events() )
        {
            if( e.type == ui::event_type::context_menu )
            {
                for( const auto& [ name, row ] : m_action_rows )
                {
                    if( m_doc.within( e.target, row ) )
                    {
                        select( name );
                        m_menu_kind = menu_kind::action;
                        m_menu_action = name;
                        m_menu.open( { ui::menu_item::action( menu_rename, std::string( m_texts( "input.rename" ) ) ),
                                       ui::menu_item::action( menu_remove, std::string( m_texts( "input.remove" ) ) ) },
                                     e.position );
                    }
                }
                continue;
            }
            if( e.type != ui::event_type::click )
            {
                continue;
            }
            for( const auto& [ name, row ] : m_action_rows )
            {
                if( m_doc.within( e.target, row ) )
                {
                    select( name );
                }
            }
            for( std::size_t i = 0; i < m_rows.size(); ++i )
            {
                if( m_doc.within( e.target, m_rows[ i ].remove ) )
                {
                    const std::string name = m_texts.format( "undo.input_remove", m_source.lines[ m_rows[ i ].line ].source );
                    change( ninput_remove_line( text(), m_source.lines[ m_rows[ i ].line ] ), name );
                    return;
                }
                if( m_doc.within( e.target, m_rows[ i ].direction ) )
                {
                    open_direction_menu( i );
                }
            }
            if( m_capture.valid() && m_doc.within( e.target, m_capture ) )
            {
                m_capturing = true;   // 次のフレームから待つ(この押したボタンは入れない)
                m_doc.add_class( m_capture, "in-waiting" );
                m_doc.set_text( m_doc.first_child( m_capture ), m_texts( "input.capturing" ) );
            }
        }
        refresh_live( frame );
    }

    void input_document::process_capture( const editor_frame& frame )
    {
        if( frame.raw.pressed( platform::key::escape ) )
        {
            m_capturing = false;
            m_detail_dirty = true;
            return;
        }
        if( const std::optional<platform::input_binding> b = platform::first_pressed_input( frame.raw, frame.gamepads ) )
        {
            m_capturing = false;
            add_binding( platform::format_input_binding( *b ) );
        }
    }

    bool input_document::process_fields()
    {
        const auto run = [ & ]( ui::text_field& f ) { f.process(); };
        run( *m_new_action );
        if( m_new_action->submitted() && !m_new_action->text().empty() )
        {
            const std::string name = m_new_action->text();
            m_new_action->set_text( "" );
            const std::vector<std::string> names = actions();
            if( name.find_first_of( " \t#" ) == std::string::npos && std::ranges::find( names, name ) == names.end() )
            {
                m_pending.push_back( name );
                rebuild_list();
            }
            select( name );
            return true;
        }
        if( m_name )
        {
            run( *m_name );
            if( m_name_commit.committed( *m_name, m_name_original ) && !m_name->text().empty() )
            {
                rename( m_selected, m_name->text() );
                m_detail_dirty = true;
                return true;
            }
        }
        if( m_add )
        {
            run( *m_add );
            if( m_add->submitted() && !m_add->text().empty() )
            {
                add_binding( m_add->text() );
                m_refocus_add = true;
                return true;
            }
        }
        for( row_entry& r : m_rows )
        {
            run( *r.source );
            run( *r.scale );
            const ninput_line& l = m_source.lines[ r.line ];
            const bool source_done = r.source_commit.committed( *r.source, r.source_original );
            const bool scale_done = r.scale_commit.committed( *r.scale, r.scale_original );
            if( source_done || scale_done )
            {
                const std::string input = ninput_compose( r.source->text(), l.direction, r.scale->text() );
                change( ninput_set_input( text(), l, input ), m_texts.format( "undo.input_change", m_selected ) );
                return true;
            }
        }
        return false;
    }

    void input_document::open_direction_menu( std::size_t row )
    {
        const std::string& current = m_source.lines[ m_rows[ row ].line ].direction;
        std::vector<ui::menu_item> items;
        for( u32 i = 0; i < directions.size(); ++i )
        {
            const std::string label = directions[ i ].empty() ? std::string( m_texts( "input.direction_none" ) ) : std::string( directions[ i ] );
            items.push_back( ui::menu_item::check( menu_direction + i, label, directions[ i ] == current ) );
        }
        m_menu_kind = menu_kind::direction;
        m_menu_row = row;
        const ui::rect r = m_doc.bounds( m_rows[ row ].direction );
        m_menu.open( std::move( items ), glm::vec2( r.min.x, r.max.y ) );
    }

    void input_document::handle_menu()
    {
        const std::optional<u32> chosen = m_menu.selected();
        if( !chosen )
        {
            return;
        }
        switch( std::exchange( m_menu_kind, menu_kind::none ) )
        {
        case menu_kind::action:
            if( *chosen == menu_rename && m_name )
            {
                m_input.set_focus( m_name->box() );
                m_name->select_all();
            }
            else if( *chosen == menu_remove )
            {
                remove_action( m_menu_action );
            }
            break;
        case menu_kind::direction:
            if( *chosen >= menu_direction && *chosen < menu_direction + directions.size() && m_menu_row < m_rows.size() )
            {
                const ninput_line& l = m_source.lines[ m_rows[ m_menu_row ].line ];
                const std::string input = ninput_compose( l.source, directions[ *chosen - menu_direction ], l.scale );
                change( ninput_set_input( text(), l, input ), m_texts.format( "undo.input_change", m_selected ) );
            }
            break;
        case menu_kind::none: break;
        }
    }

    // 今の値: ゲームに渡した入力から、同じ割り当てで計算する
    void input_document::refresh_live( const editor_frame& frame )
    {
        if( !m_live_text.valid() || !m_doc.alive( m_live_text ) )
        {
            return;
        }
        std::string shown;
        if( frame.game_input == nullptr )
        {
            shown = m_texts( "input.live_idle" );
        }
        else
        {
            m_live.update( *frame.game_input, frame.game_gamepads );
            const glm::vec2 v = m_live.axis2( m_selected );
            shown = m_texts.format( "input.live", m_live.down( m_selected ) ? "●" : "○", m_live.axis( m_selected ), v.x, v.y );
        }
        if( m_doc.text( m_live_text ) != shown )
        {
            m_doc.set_text( m_live_text, shown );
        }
    }
}
