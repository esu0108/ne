#include "nss_document.h"

#include "editor_theme.h"
#include "panel_helpers.h"

#include "ne/core/utf8.h"
#include "ne/ui/style_sheet.h"

#include "style_cascade.h"

#include <format>
#include <utility>

namespace ne::editor
{
    namespace
    {
        constexpr float message_check_delay = 0.3f;   // 規則の中を変えたとき、全体を読んで知らせを作るまで待つ秒数

        constexpr std::string_view style = R"nss(
.nd-pane { padding: 4px 6px; gap: 1px; }
.nd-row { height: 24px; padding: 0 4px 0 6px; border-radius: 4px; gap: 4px; cursor: pointer; }
.nd-row:hover { background: $hover-soft; }
.nd-row.nd-selected { background: $accent-33; }
.nd-selector { font-size: 12px; color: $text-body; white-space: nowrap; overflow: hidden; }
.nd-line { font-size: 10px; color: $text-faint; white-space: nowrap; }
.nd-remove { width: 18px; height: 18px; border-radius: 4px; justify-content: center; cursor: pointer; }
.nd-remove:hover { background: $hover; }
.nd-remove-icon { width: 10px; height: 10px; color: $text-faint; }
.nd-field { height: 24px; border-radius: 4px; background: $field; border: 1px $border; padding: 0 6px; margin: 4px 0; }
.nd-message { font-size: 11px; color: $warning; padding: 6px; white-space: nowrap; overflow: hidden; }
.nd-note { font-size: 11px; color: $text-faint; padding: 8px; }
)nss";

        std::unique_ptr<ui::text_field> make_field( ui::document& doc, ui::interaction& input, ui::clipboard* board, ui::node parent, std::string_view placeholder )
        {
            ui::layout_style box = row_layout( 24.0f );
            auto field = std::make_unique<ui::text_field>( doc, input, parent, editor_field_options( 12.0f, board, placeholder ), box );
            doc.add_class( field->box(), "nd-field" );
            return field;
        }
    }

    std::string_view nss_document::style_text() noexcept { return style; }

    nss_document::nss_document( nss_document_desc desc )
        : text_file_document( std::move( desc.file ) ), m_doc( desc.host.doc ), m_input( desc.host.input ), m_texts( desc.host.texts ), m_clipboard( desc.host.clipboard ), m_picker( desc.host.root, desc.host.texts, desc.host.clipboard ),
          m_panels{ desc.panel },
          m_split( desc.host.doc, desc.host.input, desc.host.view, { .panes = { { .size = 260.0f, .min = 160.0f }, { .min = 240.0f, .grow = true } } } )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_nss_document.nss", style );
        m_rule_sheet = shared_style_sheet( m_doc, "editor_nss_rule.nss", nss_rule_view::style_text() );

        // 左: 規則の一覧、足すフィールド、書き間違い
        ui::layout_style& left = m_doc.edit_layout( m_split.pane( 0 ) );
        left.direction = ui::flex_direction::column;
        ui::layout_style column = scroll_column();
        column.flex_grow = 1.0f;
        column.flex_basis = ui::length::px( 0.0f );
        m_list = m_doc.create( m_split.pane( 0 ), "nd-pane", column );
        const ui::node bottom = m_doc.create( m_split.pane( 0 ), "nd-pane", column_layout() );
        m_new_rule = make_field( m_doc, m_input, m_clipboard, bottom, m_texts( "nss.new_rule" ) );
        m_message = m_doc.create_text( m_split.pane( 0 ), "" );
        m_doc.set_classes( m_message, "nd-message status-hidden" );

        // 右: 選んだ規則
        ui::layout_style& right = m_doc.edit_layout( m_split.pane( 1 ) );
        right.direction = ui::flex_direction::column;
        m_detail = m_doc.create( m_split.pane( 1 ), "nd-pane", column );

        open();
        select( m_source.rules.empty() ? std::nullopt : std::optional<u32>( 0 ) );
    }

    nss_document::~nss_document()
    {
        m_view.reset();
        m_selector.reset();
        m_new_rule.reset();
    }

    std::string nss_document::file_name() const { return m_texts.format( "document.nss", title() ); }

    std::string nss_document::status() const { return m_texts.format( "nss.status", m_source.rules.size(), m_messages.size() ); }

    bool nss_document::interacting() const
    {
        return m_view && m_view->dragging();
    }

    bool nss_document::typing() const
    {
        return m_new_rule->focused() || ( m_selector && m_selector->focused() ) || ( m_view && m_view->editing() );
    }

    bool nss_document::read_failed( std::string_view reason )
    {
        (void)reason;
        m_messages = { m_texts.format( "nss.cannot_read", path_to_utf8( file() ) ) };
        rebuild_list();
        return false;
    }

    void nss_document::update( float delta_time )
    {
        text_file_document::update( delta_time );
        if( m_check_delay > 0.0f )
        {
            m_check_delay -= delta_time;
            if( m_check_delay <= 0.0f )
            {
                check_messages();
            }
        }
        const bool editing = ( m_selector && m_selector->focused() ) || ( m_view && m_view->editing() );
        if( m_detail_dirty && !editing )
        {
            rebuild_detail();
        }
    }

    void nss_document::text_changed()
    {
        const bool one_rule = m_source.update( m_parsed_text, text() );   // 値を 1 つ決めただけなら、その規則だけ読み直す
        m_parsed_text = text();
        if( one_rule )
        {
            m_check_delay = message_check_delay;   // 全体を読む知らせは、変えるのが止まってから
        }
        else
        {
            m_check_delay = 0.0f;
            check_messages();
        }
        if( m_selected && *m_selected >= m_source.rules.size() )
        {
            m_selected = m_source.rules.empty() ? std::nullopt : std::optional<u32>( static_cast<u32>( m_source.rules.size() - 1 ) );
        }
        rebuild_list();
        m_detail_dirty = true;
    }

    void nss_document::select( std::optional<u32> rule )
    {
        m_selected = rule && *rule < m_source.rules.size() ? rule : std::nullopt;
        for( u32 i = 0; i < m_rows.size(); ++i )
        {
            m_doc.toggle_class( m_rows[ i ].box, "nd-selected", m_selected == i );
        }
        m_detail_dirty = true;
    }

    ui::node nss_document::rule_row( u32 rule ) const noexcept { return rule < m_rows.size() ? m_rows[ rule ].box : ui::node{}; }

    ui::node nss_document::remove_rule_button( u32 rule ) const noexcept { return rule < m_rows.size() ? m_rows[ rule ].remove : ui::node{}; }

    // 一覧を規則に合わせる(行は使い回し、変わった文字だけ書き換える。数が変わった分だけ作る・消す)
    void nss_document::rebuild_list()
    {
        while( m_rows.size() > m_source.rules.size() )
        {
            m_doc.destroy( m_rows.back().box );
            m_rows.pop_back();
        }
        while( m_rows.size() < m_source.rules.size() )
        {
            row r;
            r.box = m_doc.create( m_list, "nd-row", row_layout( 24.0f ) );
            r.selector = m_doc.create_text( r.box, "", {}, grow_layout() );
            m_doc.set_classes( r.selector, "nd-selector" );
            r.line = m_doc.create_text( r.box, "" );
            m_doc.set_classes( r.line, "nd-line" );
            r.remove = m_doc.create( r.box, "nd-remove", square_layout( 18.0f ) );
            m_doc.set_classes( m_doc.create_icon( r.remove, "x", fixed_size( 10.0f ) ), "nd-remove-icon" );
            m_rows.push_back( r );
        }
        for( u32 i = 0; i < m_rows.size(); ++i )
        {
            const nss_rule& rule = m_source.rules[ i ];
            m_doc.set_text( m_rows[ i ].selector, rule.selector );
            m_doc.set_text( m_rows[ i ].line, std::format( "{}", rule.line ) );
            m_doc.toggle_class( m_rows[ i ].box, "nd-selected", m_selected == i );
        }
        show_messages();
    }

    // 読めない宣言などの知らせ(描くための読み方 ui::parse_style_sheet() で全体を読む)
    void nss_document::check_messages()
    {
        ui::style_sheet check;
        m_messages = ui::parse_style_sheet( text(), check, title() ).messages;
        show_messages();
    }

    void nss_document::show_messages()
    {
        m_doc.set_text( m_message, m_messages.empty() ? std::string() : m_texts.format( "ui_layout.errors", m_messages.size(), m_messages.front() ) );
        m_doc.toggle_class( m_message, "status-hidden", m_messages.empty() );
    }

    void nss_document::rebuild_detail()
    {
        m_detail_dirty = false;
        m_view.reset();
        m_selector.reset();
        destroy_children( m_doc, m_detail );
        if( !m_selected )
        {
            m_doc.set_classes( m_doc.create_text( m_detail, m_texts( "nss.no_selection" ) ), "nd-note" );
            return;
        }
        const nss_rule& rule = m_source.rules[ *m_selected ];
        m_selector = make_field( m_doc, m_input, m_clipboard, m_detail, m_texts( "nss.selector" ) );
        m_selector->set_text( rule.selector );
        m_selector_original = rule.selector;
        m_selector_commit.reset();
        cascade_state state;
        const std::vector<matched_declaration> flags = check_declarations( m_source, rule, state );
        m_view = std::make_unique<nss_rule_view>( m_doc, m_input, m_picker, m_detail, m_texts, m_clipboard );
        m_view->show( rule, flags, std::format( "{}:{}", title(), rule.line ), &m_source );
    }

    void nss_document::apply( const nss_rule_edit& edit )
    {
        const nss_rule& rule = m_source.rules[ *m_selected ];
        switch( edit.what )
        {
        case nss_rule_edit::kind::set_value:
        {
            const nss_declaration& d = rule.declarations[ edit.declaration ];
            change( nss_set_value( text(), d, edit.value ), m_texts.format( "undo.nss_value", d.name ) );
            break;
        }
        case nss_rule_edit::kind::remove:
        {
            const nss_declaration& d = rule.declarations[ edit.declaration ];
            const std::string name = m_texts.format( "undo.nss_remove", d.name );
            change( nss_remove_declaration( text(), d ), name );
            break;
        }
        case nss_rule_edit::kind::add:
            change( nss_add_declaration( text(), rule, edit.name, edit.value ), m_texts.format( "undo.nss_add", edit.name ) );
            break;
        }
    }

    void nss_document::process( const editor_frame& )
    {
        m_split.process();   // 列の境目のドラッグ
        m_picker.process();   // 色を選ぶポップアップ(規則のフィールドが読む)
        // 規則を足す
        m_new_rule->process();
        if( m_new_rule->submitted() && !m_new_rule->text().empty() )
        {
            const std::string selector = m_new_rule->text();
            m_new_rule->set_text( "" );
            change( nss_add_rule( text(), selector ), m_texts.format( "undo.nss_add_rule", selector ) );
            select( static_cast<u32>( m_source.rules.size() - 1 ) );
            return;
        }
        // セレクターを直す
        if( m_selector && m_selected )
        {
            m_selector->process();
            if( m_selector_commit.committed( *m_selector, m_selector_original ) && !m_selector->text().empty() )
            {
                change( nss_set_selector( text(), m_source.rules[ *m_selected ], m_selector->text() ), m_texts( "undo.nss_selector" ) );
                return;
            }
        }
        // 宣言を直す
        if( m_view && m_selected )
        {
            if( const std::optional<nss_rule_edit> edit = m_view->process() )
            {
                const nss_rule_view::focus kept = nss_rule_view::after( *edit, m_view->current_focus() );
                apply( *edit );
                if( edit->live )
                {
                    return;   // ドラッグの途中: 文字だけ書き換え、離したときに作り直す
                }
                rebuild_detail();   // 直したフィールドにフォーカスがあっても作り直す
                m_view->restore_focus( kept );
                return;
            }
        }
        // 一覧: 消す・選ぶ
        for( const ui::event& e : m_input.events() )
        {
            if( e.type != ui::event_type::click )
            {
                continue;
            }
            for( u32 i = 0; i < m_rows.size(); ++i )
            {
                if( m_doc.within( e.target, m_rows[ i ].remove ) )
                {
                    const std::string name = m_texts.format( "undo.nss_remove_rule", m_source.rules[ i ].selector );
                    change( nss_remove_rule( text(), m_source.rules[ i ] ), name );
                    select( m_selected );
                    return;
                }
                if( m_doc.within( e.target, m_rows[ i ].box ) )
                {
                    select( i );
                }
            }
        }
    }
}
