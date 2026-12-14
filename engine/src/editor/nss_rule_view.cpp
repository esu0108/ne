#include "nss_rule_view.h"

#include "editor_theme.h"
#include "panel_helpers.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <utility>

namespace ne::editor
{
    namespace
    {
        constexpr std::string_view style = R"nss(
.nr-box { gap: 1px; padding: 4px 0 6px; }
.nr-head { height: 22px; gap: 6px; padding: 0 6px; }
.nr-selector { font-size: 12px; font-weight: 600; color: $accent-text; white-space: nowrap; overflow: hidden; }
.nr-where { height: 16px; padding: 0 5px; border-radius: 3px; background: $hover-faint; font-size: 10px; color: $text-faint; white-space: nowrap; }
.nr-row { height: 24px; gap: 4px; padding: 0 4px 0 14px; }
.nr-name { width: 120px; font-size: 11px; color: $text-label; white-space: nowrap; overflow: hidden; }
.nr-value { height: 22px; border-radius: 4px; background: $field; border: 1px $border; padding: 0 4px; }
.nr-overridden .nr-name { text-decoration: line-through; color: $text-faint; }
.nr-overridden .nr-value { opacity: 0.5; }
.nr-invalid .nr-name { color: $warning; }
.nr-remove { width: 18px; height: 18px; border-radius: 4px; justify-content: center; cursor: pointer; }
.nr-remove:hover { background: $hover; }
.nr-remove-icon { width: 10px; height: 10px; color: $text-faint; }
.nr-new { opacity: 0.8; }
.nr-scrub { cursor: ew-resize; }
.nr-scrub:hover { color: $accent-text; }
.nr-choices { width: 18px; height: 18px; border-radius: 4px; justify-content: center; cursor: pointer; }
.nr-choices:hover { background: $hover; }
.nr-choices-icon { width: 10px; height: 10px; color: $text-muted; }
.nr-swatch { width: 14px; height: 14px; border-radius: 3px; border: 1px $border; cursor: pointer; }
.nr-swatch-open { border-color: $accent; }
.nr-chips { flex-direction: row; flex-wrap: wrap; gap: 4px; padding: 2px 4px 4px 14px; }
.nr-chip { height: 20px; padding: 0 7px; border-radius: 10px; border: 1px $border; justify-content: center; cursor: pointer; }
.nr-chip:hover { background: $hover; }
.nr-chip-current { border-color: $accent; background: $accent-14; }
.nr-chip-label { font-size: 11px; color: $text-body; white-space: nowrap; }
)nss";

        constexpr float shift_scale = 10.0f;   // Shift を押しながらドラッグ
        constexpr float fine_scale = 0.1f;     // Ctrl を押しながらドラッグ

        // 値の中の最初の数(符号・小数点を含む)の位置。言葉の途中の数(#ff00ff・$space-2)は数にしない
        std::optional<std::pair<std::size_t, std::size_t>> first_number( std::string_view value ) noexcept
        {
            const auto is_digit = []( char c ) { return c >= '0' && c <= '9'; };
            for( std::size_t i = 0; i < value.size(); ++i )
            {
                const char c = value[ i ];
                const bool next_digit = i + 1 < value.size() && ( is_digit( value[ i + 1 ] ) || value[ i + 1 ] == '.' );
                const bool start = is_digit( c ) || ( ( c == '-' || c == '.' ) && next_digit );
                const bool separated = i == 0 || value[ i - 1 ] == ' ' || value[ i - 1 ] == '(' || value[ i - 1 ] == ',';
                if( !start || !separated )
                {
                    continue;
                }
                std::size_t end = i + 1;
                while( end < value.size() && ( is_digit( value[ end ] ) || value[ end ] == '.' ) )
                {
                    ++end;
                }
                return std::pair{ i, end };
            }
            return std::nullopt;
        }

        std::string format_number( float v )
        {
            std::string out = std::format( "{:.2f}", v );
            while( out.back() == '0' )
            {
                out.pop_back();
            }
            if( out.back() == '.' )
            {
                out.pop_back();
            }
            return out == "-0" ? "0" : out;
        }

        // 色相の帯の 6 つの区切りの色

        std::unique_ptr<ui::text_field> make_field( ui::document& doc, ui::interaction& input, ui::clipboard* board, ui::node parent, std::string_view placeholder,
                                                    const ui::layout_style& layout )
        {
            auto field = std::make_unique<ui::text_field>( doc, input, parent, editor_field_options( 11.0f, board, placeholder ), layout );
            doc.add_class( field->box(), "nr-value" );
            return field;
        }
    }

    void nss_rule_view::set_value_choices( std::string property, std::vector<std::string> values )
    {
        std::erase_if( m_value_choices, [ & ]( const auto& c ) { return c.first == property; } );
        m_value_choices.emplace_back( std::move( property ), std::move( values ) );
    }

    std::vector<std::string> nss_rule_view::choices_of( std::string_view property, const ui::style_property_info* info ) const
    {
        for( const auto& [ name, values ] : m_value_choices )
        {
            if( name == property )
            {
                return values;
            }
        }
        if( info != nullptr && info->kind == ui::style_value_kind::keyword )
        {
            return { info->keywords.begin(), info->keywords.end() };
        }
        return {};
    }

    std::string_view nss_rule_view::style_text() noexcept { return style; }

    scrub_rule scrub_rule_of( std::string_view property, ui::style_value_kind kind ) noexcept
    {
        if( property == "opacity" )
        {
            return { .step = 0.01f, .min = 0.0f, .max = 1.0f };
        }
        if( property == "line-height" )
        {
            return { .step = 0.01f, .min = 0.0f };
        }
        if( property == "font-weight" )
        {
            return { .step = 10.0f, .min = 100.0f, .max = 900.0f };
        }
        if( kind == ui::style_value_kind::number )
        {
            return { .step = 0.05f, .min = 0.0f };   // flex-grow・flex-shrink
        }
        // 長さ: 余白の外側・位置は負にもなる
        const bool signed_length = property.starts_with( "margin" ) || property == "inset" || property == "left" || property == "right" ||
                                   property == "top" || property == "bottom";
        scrub_rule rule{ .step = 1.0f, .unit = "px" };
        if( !signed_length )
        {
            rule.min = 0.0f;
        }
        return rule;
    }

    std::string scrub_value( std::string_view value, float pixels, const scrub_rule& rule )
    {
        const auto number = first_number( value );
        float v = 0.0f;
        if( number )
        {
            (void)std::from_chars( value.data() + number->first, value.data() + number->second, v );
        }
        v += pixels * rule.step;
        if( rule.min )
        {
            v = std::max( v, *rule.min );
        }
        if( rule.max )
        {
            v = std::min( v, *rule.max );
        }
        if( rule.step >= 1.0f )
        {
            v = std::round( v / rule.step ) * rule.step;   // 1px・10 ずつ
        }
        if( !number )
        {
            return format_number( v ) + std::string( rule.unit );   // auto など: 数にする
        }
        return std::string( value.substr( 0, number->first ) ) + format_number( v ) + std::string( value.substr( number->second ) );
    }

    std::string format_color( ui::color c )
    {
        return c.a == 255 ? std::format( "#{:02x}{:02x}{:02x}", c.r, c.g, c.b ) : std::format( "#{:02x}{:02x}{:02x}{:02x}", c.r, c.g, c.b, c.a );
    }

    std::vector<std::string_view> property_suggestions( std::string_view typed, std::size_t limit )
    {
        const std::string wanted = ascii_lower( typed );
        std::vector<std::string_view> front;
        std::vector<std::string_view> middle;
        if( wanted.empty() )
        {
            return front;
        }
        for( const ui::style_property_info& p : ui::style_properties() )
        {
            if( p.name == wanted )
            {
                continue;
            }
            const std::size_t at = p.name.find( wanted );
            if( at != std::string_view::npos )
            {
                ( at == 0 ? front : middle ).push_back( p.name );
            }
        }
        front.insert( front.end(), middle.begin(), middle.end() );
        if( front.size() > limit )
        {
            front.resize( limit );
        }
        return front;
    }

    nss_rule_view::nss_rule_view( ui::document& doc, ui::interaction& input, color_picker& shared_picker, ui::node parent, const text_catalog& texts,
                                  ui::clipboard* board )
        : m_doc( doc ), m_input( input ), m_texts( texts ), m_board( board ), m_picker( shared_picker )
    {
        m_box = m_doc.create( parent, "nr-box", column_layout() );
    }

    nss_rule_view::~nss_rule_view()
    {
        m_lines.clear();
        m_new_name.reset();
        m_new_value.reset();
        if( m_doc.alive( m_box ) )
        {
            m_doc.destroy( m_box );
        }
    }

    std::string nss_rule_view::expanded( std::string_view value ) const
    {
        return m_variables.variables.empty() ? std::string( value ) : m_variables.expand( value );
    }

    void nss_rule_view::show( const nss_rule& rule, std::span<const matched_declaration> flags, std::string_view location, const nss_source* source )
    {
        const bool kept_picker = picker_open();   // 作り直した後も同じ宣言の色見本を追う(restore_focus)
        m_lines.clear();
        m_new_name.reset();
        m_new_value.reset();
        m_chip_box = {};
        m_chips.clear();
        m_chip_values.clear();
        m_chip_use = chip_use::none;
        m_suggested.clear();
        if( !kept_picker )
        {
            m_picker_live.reset();
        }
        m_grab = grab::none;
        m_variables.variables = source ? source->variables : std::vector<nss_variable>();
        destroy_children( m_doc, m_box );

        const ui::node head = m_doc.create( m_box, "nr-head", row_layout( 22.0f ) );
        m_doc.set_classes( m_doc.create_text( head, rule.selector, {}, grow_layout() ), "nr-selector" );
        m_doc.set_classes( m_doc.create_text( head, location ), "nr-where" );

        for( u32 i = 0; i < rule.declarations.size(); ++i )
        {
            const nss_declaration& d = rule.declarations[ i ];
            line l;
            l.property = d.name;
            l.info = ui::find_style_property( d.name );
            const ui::style_value_kind kind = l.info ? l.info->kind : ui::style_value_kind::other;
            l.row = m_doc.create( m_box, "nr-row", row_layout( 24.0f ) );
            if( i < flags.size() && flags[ i ].overridden )
            {
                m_doc.add_class( l.row, "nr-overridden" );
            }
            if( i < flags.size() && flags[ i ].invalid )
            {
                m_doc.add_class( l.row, "nr-invalid" );
            }
            l.name = m_doc.create_text( l.row, d.name );
            m_doc.set_classes( l.name, kind == ui::style_value_kind::length || kind == ui::style_value_kind::number ? "nr-name nr-scrub" : "nr-name" );
            if( kind == ui::style_value_kind::color )
            {
                l.swatch = m_doc.create( l.row, "nr-swatch" );
                if( const auto c = ui::parse_style_color( expanded( d.value ) ) )
                {
                    m_doc.edit_visual( l.swatch ).background.fill = *c;
                }
            }
            l.value = make_field( m_doc, m_input, m_board, l.row, {}, grow_layout() );
            l.value->set_text( d.value );
            l.original = d.value;
            if( !choices_of( d.name, l.info ).empty() )
            {
                l.choices = m_doc.create( l.row, "nr-choices", square_layout( 18.0f ) );
                m_doc.set_classes( m_doc.create_icon( l.choices, "chevron-down", fixed_size( 10.0f ) ), "nr-choices-icon" );
            }
            l.remove = m_doc.create( l.row, "nr-remove", square_layout( 18.0f ) );
            m_doc.set_classes( m_doc.create_icon( l.remove, "x", fixed_size( 10.0f ) ), "nr-remove-icon" );
            m_lines.push_back( std::move( l ) );
        }
        m_new_row = m_doc.create( m_box, "nr-row nr-new", row_layout( 24.0f ) );
        ui::layout_style name = fixed_size( 120.0f );
        name.height = ui::length::px( 22.0f );
        m_new_name = make_field( m_doc, m_input, m_board, m_new_row, m_texts( "ui_layout.new_property" ), name );
        m_new_value = make_field( m_doc, m_input, m_board, m_new_row, m_texts( "ui_layout.new_value" ), grow_layout() );
    }

    // --- 選択肢・候補の並び ---

    void nss_rule_view::show_chips( ui::node after_node, std::vector<std::string> values, chip_use use, std::string_view current )
    {
        close_chips();
        if( values.empty() )
        {
            return;
        }
        m_chip_box = m_doc.create( m_box, "nr-chips" );
        m_doc.move( m_chip_box, m_box, m_doc.next_sibling( after_node ) );   // 行のすぐ下
        for( const std::string& value : values )
        {
            const ui::node chip = m_doc.create( m_chip_box, value == current ? "nr-chip nr-chip-current" : "nr-chip" );
            m_doc.set_classes( m_doc.create_text( chip, value ), "nr-chip-label" );
            m_chips.push_back( chip );
        }
        m_chip_values = std::move( values );
        m_chip_use = use;
    }

    void nss_rule_view::close_chips()
    {
        if( m_chip_box.valid() && m_doc.alive( m_chip_box ) )
        {
            m_doc.destroy( m_chip_box );
        }
        m_chip_box = {};
        m_chips.clear();
        m_chip_values.clear();
        m_chip_use = chip_use::none;
    }

    void nss_rule_view::refresh_suggestions()
    {
        const std::string typed = m_new_name ? m_new_name->text() : std::string();
        if( typed == m_suggested )
        {
            return;
        }
        m_suggested = typed;
        if( m_chip_use == chip_use::keyword )
        {
            return;   // 宣言の選択肢を開いている
        }
        if( const ui::style_property_info* info = ui::find_style_property( typed ) )
        {
            if( std::vector<std::string> choices = choices_of( typed, info ); !choices.empty() )
            {
                // 名前が決まった: 値の候補(押すと足す)
                show_chips( m_new_row, std::move( choices ), chip_use::new_keyword, {} );
                return;
            }
        }
        std::vector<std::string> names;
        for( const std::string_view n : property_suggestions( typed, 12 ) )
        {
            names.emplace_back( n );
        }
        show_chips( m_new_row, std::move( names ), chip_use::new_name, {} );
    }

    // --- カラーピッカー ---

    glm::vec4 nss_rule_view::picker_value( u32 index ) const
    {
        return from_ui_color( ui::parse_style_color( expanded( m_lines[ index ].value->text() ) ).value_or( ui::color::white() ) );
    }

    color_picker_options nss_rule_view::picker_options( u32 index ) const
    {
        color_picker_options options{ .alpha = true, .title = m_lines[ index ].property };
        for( const nss_variable& v : m_variables.variables )
        {
            if( const auto value = ui::parse_style_color( m_variables.expand( v.value ) ) )
            {
                options.names.push_back( { .name = "$" + v.name, .linear = from_ui_color( *value ) } );
            }
        }
        return options;
    }

    void nss_rule_view::open_picker( u32 index )
    {
        close_chips();
        if( index >= m_lines.size() || !m_lines[ index ].swatch.valid() )
        {
            return;
        }
        m_picker_line = index;
        if( m_picker.is_open() )
        {
            m_picker.set_anchor( m_doc, m_lines[ index ].swatch );   // 規則のフィールドを作り直した: 開いたまま新しい色見本を追う
        }
        else
        {
            m_picker.open( picker_value( index ), picker_options( index ), m_doc, m_lines[ index ].swatch );
        }
    }

    bool nss_rule_view::picker_open() const noexcept
    {
        return m_picker_line < m_lines.size() && m_lines[ m_picker_line ].swatch.valid() && m_picker.anchored_to( m_doc, m_lines[ m_picker_line ].swatch );
    }

    void nss_rule_view::close_picker()
    {
        if( picker_open() )
        {
            m_picker.close();
        }
        m_picker_live.reset();
    }

    // 色を選んだ: ドラッグの間は live、離したら(閉じたら)決める。名前付きの色はその名前($変数)を書く
    std::optional<nss_rule_edit> nss_rule_view::process_picker()
    {
        for( u32 i = 0; i < m_lines.size(); ++i )
        {
            if( m_lines[ i ].swatch.valid() )
            {
                m_doc.toggle_class( m_lines[ i ].swatch, "nr-swatch-open", m_picker.anchored_to( m_doc, m_lines[ i ].swatch ) );
            }
        }
        if( !picker_open() )
        {
            if( m_picker_live && m_picker_line < m_lines.size() )   // ドラッグの途中で閉じた: 途中の値で決める
            {
                std::string value = std::move( *m_picker_live );
                m_picker_live.reset();
                return set_live( m_picker_line, std::move( value ), false );
            }
            return std::nullopt;
        }
        if( const auto next = m_picker.changed() )
        {
            std::string value = m_picker.chosen_name() ? *m_picker.chosen_name() : format_color( to_ui_color( *next ) );
            if( m_picker.dragging() )
            {
                m_picker_live = value;
                return set_live( m_picker_line, std::move( value ), true );
            }
            m_picker_live.reset();
            return set_live( m_picker_line, std::move( value ), false );
        }
        if( m_picker_live && !m_picker.dragging() )
        {
            std::string value = std::move( *m_picker_live );
            m_picker_live.reset();
            return set_live( m_picker_line, std::move( value ), false );
        }
        return std::nullopt;
    }

    // --- 状態 ---

    bool nss_rule_view::dragging() const noexcept
    {
        return m_grab != grab::none || ( picker_open() && m_picker.dragging() );
    }

    bool nss_rule_view::editing() const noexcept
    {
        if( dragging() || ( picker_open() && m_picker.typing() ) )
        {
            return true;
        }
        for( const line& l : m_lines )
        {
            if( l.value->focused() )
            {
                return true;
            }
        }
        return ( m_new_name && m_new_name->focused() ) || ( m_new_value && m_new_value->focused() );
    }

    nss_rule_view::focus nss_rule_view::current_focus() const noexcept
    {
        if( picker_open() )
        {
            return { .at = focus::where::picker, .declaration = m_picker_line };
        }
        if( m_chip_use == chip_use::keyword )
        {
            return { .at = focus::where::choices, .declaration = m_chip_line };
        }
        for( u32 i = 0; i < m_lines.size(); ++i )
        {
            if( m_lines[ i ].value->focused() )
            {
                return { .at = focus::where::value, .declaration = i };
            }
        }
        if( m_new_name && m_new_name->focused() )
        {
            return { .at = focus::where::new_name };
        }
        if( m_new_value && m_new_value->focused() )
        {
            return { .at = focus::where::new_value };
        }
        return {};
    }

    void nss_rule_view::restore_focus( const focus& f )
    {
        if( f.at == focus::where::picker )
        {
            open_picker( f.declaration );
            return;
        }
        if( f.at == focus::where::choices )
        {
            return;   // 選んだら閉じる(開いたまま作り直すことは無い)
        }
        ui::text_field* field = nullptr;
        switch( f.at )
        {
        case focus::where::value: field = value_field( f.declaration ); break;
        case focus::where::new_name: field = m_new_name.get(); break;
        case focus::where::new_value: field = m_new_value.get(); break;
        default: break;
        }
        if( field != nullptr )
        {
            m_input.set_focus( field->box() );
            if( f.at == focus::where::value )
            {
                m_lines[ f.declaration ].commit.reset( true );
            }
        }
    }

    nss_rule_view::focus nss_rule_view::after( const nss_rule_edit& edit, const focus& now ) noexcept
    {
        if( edit.what == nss_rule_edit::kind::add )
        {
            return { .at = focus::where::new_name };
        }
        const bool on_line = now.at == focus::where::value || now.at == focus::where::picker || now.at == focus::where::choices;
        if( edit.what == nss_rule_edit::kind::remove && on_line && now.declaration > edit.declaration )
        {
            return { .at = now.at, .declaration = now.declaration - 1 };
        }
        if( edit.what == nss_rule_edit::kind::remove && on_line && now.declaration == edit.declaration )
        {
            return {};
        }
        return now;
    }

    // --- 毎フレーム ---

    std::optional<nss_rule_edit> nss_rule_view::set_live( u32 index, std::string value, bool live )
    {
        line& l = m_lines[ index ];
        l.value->set_text( value );
        if( l.swatch.valid() )
        {
            if( const auto c = ui::parse_style_color( expanded( value ) ) )
            {
                m_doc.edit_visual( l.swatch ).background.fill = *c;
            }
        }
        if( !live )
        {
            l.original = value;
        }
        return nss_rule_edit{ .what = nss_rule_edit::kind::set_value, .declaration = index, .value = std::move( value ), .live = live };
    }

    std::optional<nss_rule_edit> nss_rule_view::process_grab( const platform::input_state& raw )
    {
        const bool down = raw.down( platform::mouse_button::left );
        glm::vec2 cursor = raw.cursor;
        // 押した: 名前(数)かピッカーの所(押した位置はイベントの位置)
        const auto press = std::ranges::find_if( raw.pointer_events, []( const platform::pointer_event& e ) {
            return e.button == platform::mouse_button::left && e.down;
        } );
        if( m_grab == grab::none && press != raw.pointer_events.end() )
        {
            cursor = press->position;
            for( u32 i = 0; i < m_lines.size(); ++i )
            {
                // 名前の横の範囲と、行の高さ(字が小さくても押しやすく)
                ui::rect area = m_doc.bounds( m_lines[ i ].name );
                const ui::rect row_area = m_doc.bounds( m_lines[ i ].row );
                area.min.y = row_area.min.y;
                area.max.y = row_area.max.y;
                if( m_doc.has_class( m_lines[ i ].name, "nr-scrub" ) && area.contains( cursor ) )
                {
                    m_grab = grab::scrub;
                    m_grab_line = i;
                    m_grab_x = cursor.x;
                    m_grab_start = m_lines[ i ].value->text();
                    m_grab_last = m_grab_start;
                }
            }
        }
        if( m_grab == grab::none )
        {
            return std::nullopt;
        }
        if( m_grab_line >= m_lines.size() )
        {
            m_grab = grab::none;
            return std::nullopt;
        }
        line& l = m_lines[ m_grab_line ];
        if( !down )   // 離した: 動かしていれば決める
        {
            m_grab = grab::none;
            if( m_grab_last != m_grab_start )
            {
                return set_live( m_grab_line, m_grab_last, false );
            }
            return std::nullopt;
        }
        std::string next = m_grab_last;
        {
            float scale = 1.0f;
            if( raw.down( platform::key::shift ) )
            {
                scale = shift_scale;
            }
            else if( raw.down( platform::key::control ) )
            {
                scale = fine_scale;
            }
            const ui::style_value_kind kind = l.info ? l.info->kind : ui::style_value_kind::length;
            next = scrub_value( m_grab_start, ( cursor.x - m_grab_x ) * scale, scrub_rule_of( l.property, kind ) );
        }
        if( next == m_grab_last )
        {
            return std::nullopt;
        }
        m_grab_last = next;
        return set_live( m_grab_line, std::move( next ), true );
    }

    std::optional<nss_rule_edit> nss_rule_view::process()
    {
        const platform::input_state& raw = m_input.frame_input();
        if( std::optional<nss_rule_edit> grabbed = process_grab( raw ) )
        {
            return grabbed;
        }
        if( std::optional<nss_rule_edit> picked = process_picker() )
        {
            return picked;
        }
        if( dragging() )
        {
            return std::nullopt;
        }
        std::optional<nss_rule_edit> out;
        for( u32 i = 0; i < m_lines.size(); ++i )
        {
            line& l = m_lines[ i ];
            l.value->process();
            if( l.commit.committed( *l.value, l.original ) && !out )
            {
                out = nss_rule_edit{ .what = nss_rule_edit::kind::set_value, .declaration = i, .value = std::string( l.value->text() ) };
            }
            if( !out && m_input.clicked( l.remove ) )
            {
                out = nss_rule_edit{ .what = nss_rule_edit::kind::remove, .declaration = i };
            }
            if( !out && l.choices.valid() && m_input.clicked( l.choices ) )
            {
                const bool open = m_chip_use == chip_use::keyword && m_chip_line == i;
                close_picker();
                close_chips();
                if( !open )
                {
                    show_chips( l.row, choices_of( l.property, l.info ), chip_use::keyword, l.value->text() );
                    m_chip_line = i;
                }
            }
            if( !out && l.swatch.valid() && m_input.clicked( l.swatch ) )
            {
                close_chips();
                m_picker_line = i;
                m_picker_live.reset();
                m_picker.toggle( picker_value( i ), picker_options( i ), m_doc, l.swatch );
            }
        }
        if( m_new_name && m_new_value )
        {
            m_new_name->process();
            m_new_value->process();
            if( m_new_name->submitted() )
            {
                m_input.set_focus( m_new_value->box() );
            }
            if( !out && m_new_value->submitted() && !m_new_name->text().empty() && !m_new_value->text().empty() )
            {
                out = nss_rule_edit{ .what = nss_rule_edit::kind::add, .name = std::string( m_new_name->text() ), .value = std::string( m_new_value->text() ) };
            }
        }
        // 選択肢・候補を押した
        for( std::size_t i = 0; !out && i < m_chips.size(); ++i )
        {
            if( !m_input.clicked( m_chips[ i ] ) )
            {
                continue;
            }
            const std::string chosen = m_chip_values[ i ];
            const chip_use use = m_chip_use;
            const u32 at = m_chip_line;
            close_chips();
            switch( use )
            {
            case chip_use::keyword: out = set_live( at, chosen, false ); break;
            case chip_use::new_name:
                m_new_name->set_text( chosen );
                m_input.set_focus( m_new_value->box() );
                break;
            case chip_use::new_keyword:
                out = nss_rule_edit{ .what = nss_rule_edit::kind::add, .name = std::string( m_new_name->text() ), .value = chosen };
                break;
            case chip_use::none: break;
            }
        }
        if( !out && m_chip_use != chip_use::keyword )
        {
            refresh_suggestions();
        }
        return out;
    }

    ui::text_field* nss_rule_view::value_field( u32 declaration ) noexcept
    {
        return declaration < m_lines.size() ? m_lines[ declaration ].value.get() : nullptr;
    }

    ui::node nss_rule_view::remove_button( u32 declaration ) const noexcept
    {
        return declaration < m_lines.size() ? m_lines[ declaration ].remove : ui::node{};
    }

    ui::node nss_rule_view::row( u32 declaration ) const noexcept
    {
        return declaration < m_lines.size() ? m_lines[ declaration ].row : ui::node{};
    }

    ui::node nss_rule_view::name_label( u32 declaration ) const noexcept
    {
        return declaration < m_lines.size() ? m_lines[ declaration ].name : ui::node{};
    }

    ui::node nss_rule_view::choices_button( u32 declaration ) const noexcept
    {
        return declaration < m_lines.size() ? m_lines[ declaration ].choices : ui::node{};
    }

    ui::node nss_rule_view::swatch( u32 declaration ) const noexcept
    {
        return declaration < m_lines.size() ? m_lines[ declaration ].swatch : ui::node{};
    }
}
