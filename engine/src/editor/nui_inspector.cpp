#include "nui_inspector.h"

#include "editor_theme.h"
#include "nui_tree_view.h"
#include "panel_helpers.h"

#include <algorithm>
#include <format>
#include <utility>

namespace ne::editor
{
    namespace
    {
        constexpr std::string_view inspector_style = R"nss(
.ul-card { gap: 2px; margin: 0 0 8px; padding: 0 0 6px; border-radius: 6px; background: $hover-faint; border: 1px $border; }
.ul-heading { height: 26px; gap: 6px; padding: 0 8px; border-bottom: 1px $border; margin-bottom: 4px; }
.ul-heading-icon { width: 12px; height: 12px; color: $text-muted; }
.ul-heading-text { font-size: 11px; color: $text-label; font-weight: 600; white-space: nowrap; }
.ul-field { gap: 6px; padding: 0 6px 0 14px; }
.ul-label { width: 48px; font-size: 11px; color: $text-label; white-space: nowrap; }
.ul-value { font-size: 11px; color: $text-body; white-space: nowrap; overflow: hidden; padding: 0 6px 0 14px; }
.ul-field .ul-value { padding: 0; }
.ul-note { font-size: 11px; color: $text-faint; padding: 4px 6px 4px 14px; }
.ul-missing-value .ul-value { color: $error; }
.ul-link { cursor: pointer; border-radius: 3px; }
.ul-link:hover { background: $hover; }
.ul-link-icon { width: 10px; height: 10px; color: $text-faint; flex-shrink: 0; }
.ul-input { height: 22px; border-radius: 4px; background: $field; border: 1px $border; padding: 0 4px; }
)nss";
    }

    std::string_view nui_inspector::style_text() noexcept { return inspector_style; }

    nui_inspector::nui_inspector( ui::document& doc, ui::interaction& input, ui::ui_root& root, const text_catalog& texts, ui::clipboard* clipboard,
                                  ui::node parent, const ui_preview& preview )
        : m_doc( doc ), m_input( input ), m_texts( texts ), m_clipboard( clipboard ), m_picker( root, texts, clipboard ), m_preview( preview )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_nui_inspector.nss", inspector_style );
        m_rule_sheet = shared_style_sheet( m_doc, "editor_nss_rule.nss", nss_rule_view::style_text() );
        ui::layout_style scroll = scroll_column();
        scroll.flex_grow = 1.0f;
        scroll.flex_basis = ui::length::px( 0.0f );
        m_column = m_doc.create( parent, "ul-pane", scroll );
    }

    nui_inspector::~nui_inspector()
    {
        m_rule_views.clear();
        m_fields.clear();
    }

    void nui_inspector::invalidate() noexcept
    {
        m_dirty = true;
        m_matched_dirty = true;
    }

    const std::vector<matched_rule>& nui_inspector::matched()
    {
        if( m_matched_dirty )
        {
            m_matched_dirty = false;
            m_matched.clear();
            const std::optional<u32> chosen = m_preview.selected();
            if( const ui::node n = chosen ? m_preview.node_of( *chosen ) : ui::node{}; n.valid() )
            {
                std::vector<const nss_source*> sources;
                for( const ui_preview::sheet_file& f : m_preview.sheets() )
                {
                    sources.push_back( &f.source );
                }
                m_matched = match_style_rules( m_preview.preview(), n, sources, m_preview.forced_state() );
            }
        }
        return m_matched;
    }

    std::vector<std::string> nui_inspector::font_families() const
    {
        std::vector<std::string> out;
        for( const ui_preview::sheet_file& f : m_preview.sheets() )
        {
            for( const ui::font_face& face : f.sheet->font_faces() )
            {
                if( std::ranges::find( out, face.family ) == out.end() )
                {
                    out.push_back( face.family );
                }
            }
        }
        return out;
    }

    void nui_inspector::rebuild()
    {
        m_dirty = false;
        m_kept.reset();
        m_rule_views.clear();
        m_fields.clear();
        m_shown.clear();
        m_translation_key.clear();
        m_translation_rows.clear();
        destroy_children( m_doc, m_column );
        m_computed = {};
        ui::node card = m_column;   // 今の区切り(見出しを付けたカード)
        const auto heading = [ & ]( std::string_view key, std::string_view icon ) {
            ui::layout_style column;
            column.direction = ui::flex_direction::column;
            card = m_doc.create( m_column, "ul-card", column );
            const ui::node head = m_doc.create( card, "ul-heading", row_layout() );
            m_doc.set_classes( m_doc.create_icon( head, icon ), "ul-heading-icon" );
            m_doc.set_classes( m_doc.create_text( head, m_texts( key ) ), "ul-heading-text" );
        };
        const auto line = [ & ]( std::string_view label, std::string_view value ) {
            const ui::node r = m_doc.create( card, "ul-field", row_layout( 20.0f ) );
            m_doc.set_classes( m_doc.create_text( r, label ), "ul-label" );
            m_doc.set_classes( m_doc.create_text( r, value, {}, grow_layout() ), "ul-value" );
            return r;
        };
        const std::optional<u32> chosen = m_preview.selected();
        const ui::node n = chosen ? m_preview.node_of( *chosen ) : ui::node{};
        if( !n.valid() )
        {
            m_doc.set_classes( m_doc.create_text( m_column, m_texts( "ui_layout.no_selection" ) ), "ul-note" );
            return;
        }
        const ui::markup_element& e = m_preview.markup().elements()[ *chosen ];
        heading( "ui_layout.element", nui_look_of( e ).icon );
        line( "tag", e.tag );
        if( m_preview.editable() )
        {
            // 書いたまま直す(class は知らない名前のタグでも class 属性だけ)
            const nui_element& source = m_preview.markup_source().elements[ *chosen ];
            const auto add_field = [ & ]( std::string_view what, std::string value ) {
                const ui::node r = m_doc.create( card, "ul-field", row_layout( 24.0f ) );
                m_doc.set_classes( m_doc.create_text( r, what ), "ul-label" );
                auto text_box = std::make_unique<ui::text_field>( m_doc, m_input, r, editor_field_options( 11.0f, m_clipboard ), grow_layout() );
                m_doc.add_class( text_box->box(), "ul-input" );
                text_box->set_text( value );
                m_fields.push_back( { .what = std::string( what ), .field = std::move( text_box ), .original = std::move( value ) } );
            };
            if( !source.loose_text )
            {
                const nui_attribute* id = source.attribute( "id" );
                const nui_attribute* cls = source.attribute( "class" );
                add_field( "id", id ? id->value : std::string() );
                add_field( "class", cls ? cls->value : std::string() );
                add_field( "tooltip", e.tooltip );
            }
            if( source.loose_text || source.raw_content() )
            {
                add_field( "text", e.text );
            }
        }
        else
        {
            line( "id", e.id );
            line( "class", e.classes );
            line( "tooltip", e.tooltip );
            m_doc.set_classes( m_doc.create_text( card, m_texts( "ui_layout.not_editable" ) ), "ul-note" );
        }

        // "@キー" の文字: 言語ごとの訳(押すとローカライズのタブで直す)
        if( const std::optional<std::string_view> key = m_preview.key_of( *chosen ) )
        {
            heading( "ui_layout.translations", "font" );
            m_translation_key = std::string( *key );
            const auto link = [ & ]( std::string_view language, std::string_view label, std::string_view value ) {
                const ui::node r = line( label, value );
                m_doc.add_class( r, "ul-link" );
                m_doc.set_classes( m_doc.create_icon( r, "pencil" ), "ul-link-icon" );
                m_translation_rows.emplace_back( std::string( language ), r );
                return r;
            };
            link( "", "key", *key );
            const std::vector<std::string> languages =
                m_preview.languages().empty() ? m_preview.strings().languages() : std::vector<std::string>( m_preview.languages().begin(), m_preview.languages().end() );
            for( const std::string& language : languages )
            {
                const std::optional<std::string_view> text = m_preview.strings().find_in( language, *key );
                const ui::node r = link( language, language, text ? *text : m_texts( "ui_layout.no_translation" ) );
                m_doc.toggle_class( r, "ul-missing-value", !text );
            }
        }

        heading( "ui_layout.rules", "list" );
        m_shown = matched();
        if( m_shown.empty() )
        {
            m_doc.set_classes( m_doc.create_text( card, m_texts( "ui_layout.no_rules" ) ), "ul-note" );
        }
        const std::vector<std::string> families = font_families();
        for( const matched_rule& m : m_shown )
        {
            const ui_preview::sheet_file& f = m_preview.sheets()[ m.sheet ];
            const nss_rule& rule = f.source.rules[ m.rule ];
            auto view = std::make_unique<nss_rule_view>( m_doc, m_input, m_picker, card, m_texts, m_clipboard );
            view->set_value_choices( "font-family", families );
            view->show( rule, m.declarations, std::format( "{}:{}", f.src, rule.line ), &f.source );
            m_rule_views.push_back( std::move( view ) );
        }

        heading( "ui_layout.computed", "grid" );
        m_computed = m_doc.create_text( card, "" );
        m_doc.set_classes( m_computed, "ul-value" );
        refresh_computed();
    }

    void nui_inspector::rebuild_keeping_focus()
    {
        const std::optional<std::pair<std::size_t, nss_rule_view::focus>> kept = m_kept;
        rebuild();   // 直したフィールドにフォーカスがあっても作り直す
        if( kept && kept->first < m_rule_views.size() )
        {
            m_rule_views[ kept->first ]->restore_focus( kept->second );
        }
    }

    void nui_inspector::update()
    {
        if( m_dirty && !typing() )
        {
            rebuild();
        }
        refresh_computed();
    }

    // 計算した大きさ(プレビューを並べ直した後。値を直している間も変わる)
    void nui_inspector::refresh_computed()
    {
        const std::optional<u32> chosen = m_preview.selected();
        const ui::node n = chosen ? m_preview.node_of( *chosen ) : ui::node{};
        if( !m_computed.valid() || !m_doc.alive( m_computed ) || !n.valid() )
        {
            return;
        }
        const ui::rect r = m_preview.preview().bounds( n );
        const float scale = std::max( m_preview.settings().scale, 1e-6f );
        const std::string text = std::format( "{:.0f} × {:.0f} px · ({:.0f}, {:.0f})", r.width() / scale, r.height() / scale, r.min.x / scale, r.min.y / scale );
        if( m_doc.text( m_computed ) != text )
        {
            m_doc.set_text( m_computed, text );
        }
    }

    // 入力フィールド: Enter か外を押すと決める
    std::optional<nui_field_edit> nui_inspector::process_fields()
    {
        for( field_entry& f : m_fields )
        {
            f.field->process();
            if( f.commit.committed( *f.field, f.original ) )
            {
                return nui_field_edit{ .what = f.what, .value = f.field->text() };
            }
        }
        return std::nullopt;
    }

    std::optional<nui_translation_pick> nui_inspector::process_translations() const
    {
        for( const auto& [ language, row ] : m_translation_rows )
        {
            if( m_input.clicked( row ) )
            {
                return nui_translation_pick{ .key = m_translation_key, .language = language };
            }
        }
        return std::nullopt;
    }

    ui::node nui_inspector::translation_row( std::string_view language ) const noexcept
    {
        const auto found = std::ranges::find( m_translation_rows, language, &std::pair<std::string, ui::node>::first );
        return found == m_translation_rows.end() ? ui::node{} : found->second;
    }

    std::optional<nui_rule_edit> nui_inspector::process_rules()
    {
        for( std::size_t i = 0; i < m_rule_views.size(); ++i )
        {
            if( const std::optional<nss_rule_edit> edit = m_rule_views[ i ]->process() )
            {
                m_kept.emplace( i, nss_rule_view::after( *edit, m_rule_views[ i ]->current_focus() ) );
                return nui_rule_edit{ .target = m_shown[ i ], .edit = *edit };
            }
        }
        return std::nullopt;
    }

    void nui_inspector::focus_field( std::string_view what )
    {
        if( m_dirty )
        {
            rebuild();
        }
        if( ui::text_field* f = field( what ) )
        {
            m_input.set_focus( f->box(), ui::input_source::keyboard );
            f->select_all();
        }
    }

    bool nui_inspector::typing() const
    {
        return std::ranges::any_of( m_rule_views, []( const std::unique_ptr<nss_rule_view>& v ) { return v->editing(); } ) ||
               std::ranges::any_of( m_fields, []( const field_entry& f ) { return f.field->focused(); } );
    }

    bool nui_inspector::dragging() const
    {
        return std::ranges::any_of( m_rule_views, []( const std::unique_ptr<nss_rule_view>& v ) { return v->dragging(); } );
    }

    ui::text_field* nui_inspector::field( std::string_view what ) noexcept
    {
        for( field_entry& f : m_fields )
        {
            if( f.what == what )
            {
                return f.field.get();
            }
        }
        return nullptr;
    }
}
