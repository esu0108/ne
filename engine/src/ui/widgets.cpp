#include "ne/ui/widgets.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <string>

namespace ne::ui
{
    const style_sheet& widgets_style()
    {
        static const builtin_style_sheet builtin_sheet( R"nss(
                .ne-checkbox { flex-direction: row; align-items: center; gap: 6px; cursor: pointer; }
                .ne-checkbox-box { width: 14px; height: 14px; border-radius: 3px; border: 1px #ffffff40; background: #0f1115;
                                   justify-content: center; align-items: center; flex-shrink: 0; }
                .ne-checkbox:enabled:hover .ne-checkbox-box { border-color: #ffffff70; }
                .ne-checkbox:disabled { opacity: 0.4; cursor: default; }
                .ne-checkbox.checked .ne-checkbox-box { background: #4c8dff; border-color: #4c8dff; }
                .ne-checkbox-mark { width: 11px; height: 11px; color: #ffffff; display: none; }
                .ne-checkbox.checked .ne-checkbox-mark { display: flex; }
                .ne-checkbox-label { font-size: 12px; white-space: nowrap; }
                .ne-number { flex-direction: row; align-items: center; height: 22px; padding: 0 6px; gap: 4px; border-radius: 4px;
                             background: #0f1115; border: 1px #2a2e37; cursor: ew-resize; draggable: true; min-width: 0; }
                .ne-number:enabled:hover { border-color: #3a404c; }
                .ne-number.editing { border-color: #4c8dff; cursor: text; }
                .ne-number-label { font-size: 11px; color: #8d93a1; white-space: nowrap; flex-shrink: 0; }
                .ne-number-value { font-size: 12px; color: #d4d8e0; white-space: nowrap; flex-grow: 1; flex-shrink: 1; min-width: 0; overflow: hidden; }
                .ne-number.editing .ne-number-value { display: none; }
                .ne-number-field { flex-grow: 1; min-width: 0; height: 18px; display: none; }
                .ne-number.editing .ne-number-field { display: flex; }
                .ne-number:disabled { opacity: 0.4; cursor: default; draggable: false; }
                .ne-dropdown { flex-direction: row; align-items: center; height: 22px; padding: 0 6px 0 8px; gap: 4px; border-radius: 4px;
                               background: #0f1115; border: 1px #2a2e37; cursor: pointer; min-width: 0; }
                .ne-dropdown:enabled:hover { border-color: #3a404c; }
                .ne-dropdown-label { font-size: 12px; color: #d4d8e0; white-space: nowrap; flex-grow: 1; flex-shrink: 1; min-width: 0; overflow: hidden; }
                .ne-dropdown-arrow { width: 11px; height: 11px; color: #8d93a1; flex-shrink: 0; }
                .ne-dropdown:disabled { opacity: 0.4; cursor: default; }
            )nss",
                                                  "<ui::widgets>" );
        return builtin_sheet.sheet;
    }

    // --- checkbox ---

    checkbox::checkbox( document& doc, interaction& input, node parent, std::string_view label, const layout_style& layout )
        : m_doc( doc ), m_input( input )
    {
        m_doc.add_style_sheet( widgets_style(), style_layer::component );
        m_box = m_doc.create( parent, "ne-checkbox", layout );
        visual_style& look = m_doc.edit_visual( m_box );
        look.focusable = true;
        const node square = m_doc.create( m_box, "ne-checkbox-box" );
        m_mark = m_doc.create_icon( square, "check" );
        m_doc.set_classes( m_mark, "ne-checkbox-mark" );
        if( !label.empty() )
        {
            m_doc.set_classes( m_doc.create_text( m_box, label ), "ne-checkbox-label" );
        }
    }

    void checkbox::set_checked( bool on )
    {
        if( on != m_checked )
        {
            m_checked = on;
            m_doc.toggle_class( m_box, "checked", on );
        }
    }

    bool checkbox::enabled() const noexcept
    {
        return ( m_doc.state( m_box ) & state_bit::disabled ) == 0;
    }

    void checkbox::set_enabled( bool on )
    {
        m_doc.set_state( m_box, state_bit::disabled, !on );
    }

    void checkbox::process()
    {
        m_changed = false;
        if( enabled() && m_input.clicked( m_box ) )
        {
            set_checked( !m_checked );
            m_changed = true;
        }
    }

    checkbox::~checkbox()
    {
        m_doc.destroy( m_box );
    }

    // --- number_field ---

    number_field::number_field( document& doc, interaction& input, node parent, const number_field_options& options, const layout_style& layout )
        : m_doc( doc ), m_input( input ), m_options( options )
    {
        m_doc.add_style_sheet( widgets_style(), style_layer::component );
        m_box = m_doc.create( parent, "ne-number", layout );
        if( !m_options.label.empty() )
        {
            m_doc.set_classes( m_doc.create_text( m_box, m_options.label ), "ne-number-label" );
        }
        m_value_text = m_doc.create_text( m_box, "" );
        m_doc.set_classes( m_value_text, "ne-number-value" );
        text_field_options field_options;
        field_options.text.size = 12.0f;
        field_options.text.style.fill = color::rgb( 0xD4D8E0 );
        field_options.caret = color::rgb( 0xE6E8EB );
        field_options.selection = color::rgba( 0x4C8DFF66 );
        field_options.board = m_options.board;
        m_field = std::make_unique<text_field>( m_doc, m_input, m_box, field_options );
        m_doc.add_class( m_field->box(), "ne-number-field" );
        show();
    }

    number_field::~number_field()
    {
        m_field.reset();
        m_doc.destroy( m_box );
    }

    double number_field::clamp( double number ) const noexcept
    {
        if( m_options.integer )
        {
            number = std::round( number );
        }
        return std::clamp( number, m_options.min, m_options.max );
    }

    std::string number_field::format( double number ) const
    {
        if( m_options.integer )
        {
            return std::format( "{}", static_cast<long long>( std::llround( number ) ) );
        }
        std::string text = std::format( "{:.{}f}", number, std::max( m_options.decimals, 0 ) );
        // 終わりの 0 は削る(1.500 → 1.5、2.000 → 2)
        if( text.find( '.' ) != std::string::npos )
        {
            while( text.back() == '0' )
            {
                text.pop_back();
            }
            if( text.back() == '.' )
            {
                text.pop_back();
            }
        }
        return text == "-0" ? std::string( "0" ) : text;
    }

    void number_field::show()
    {
        const std::string text = format( m_value );
        if( m_doc.text( m_value_text ) != text )
        {
            m_doc.set_text( m_value_text, text );
        }
    }

    void number_field::set_value( double number )
    {
        if( number == m_value || m_dragging )
        {
            return;   // ドラッグ中は人の値を優先する
        }
        m_value = number;
        if( !m_editing )
        {
            show();
        }
    }

    bool number_field::enabled() const noexcept
    {
        return ( m_doc.state( m_box ) & state_bit::disabled ) == 0;
    }

    void number_field::set_enabled( bool on )
    {
        if( on == enabled() )
        {
            return;
        }
        if( !on )
        {
            if( m_editing )
            {
                end_edit( false );
            }
            m_dragging = false;
        }
        m_doc.set_state( m_box, state_bit::disabled, !on );
    }

    void number_field::begin_edit()
    {
        m_editing = true;
        m_focus_seen = false;
        m_doc.add_class( m_box, "editing" );
        m_field->set_text( format( m_value ) );
        m_field->select_all();
        m_input.set_focus( m_field->box() );
    }

    void number_field::end_edit( bool commit )
    {
        m_editing = false;
        if( m_input.focus_within( m_field->box() ) )
        {
            m_input.blur();
        }
        m_doc.remove_class( m_box, "editing" );
        if( commit )
        {
            const std::string& text = m_field->text();
            double parsed = 0.0;
            const char* first = text.data();
            const char* last = text.data() + text.size();
            while( first < last && *first == ' ' )
            {
                ++first;
            }
            if( first < last && *first == '+' )
            {
                ++first;
            }
            const auto [ end, error ] = std::from_chars( first, last, parsed );
            if( error == std::errc() && end == last )
            {
                const double next = clamp( parsed );
                if( next != m_value )
                {
                    m_value = next;
                    m_changed = true;
                }
            }
        }
        show();
    }

    void number_field::process()
    {
        const platform::input_state& input = m_input.frame_input();
        m_changed = false;
        if( !enabled() )
        {
            return;
        }
        if( m_editing )
        {
            m_field->process();
            m_focus_seen = m_focus_seen || m_field->focused();
            if( m_field->submitted() )
            {
                end_edit( true );
            }
            else if( input.pressed( platform::key::escape ) )
            {
                end_edit( false );
            }
            else if( m_focus_seen && !m_field->focused() )
            {
                end_edit( true );   // 外を押した
            }
            return;
        }
        // ドラッグで変える
        for( const event& e : m_input.events() )
        {
            if( !m_doc.within( e.target, m_box ) )
            {
                continue;
            }
            switch( e.type )
            {
            case event_type::drag_start:
                m_dragging = true;
                m_drag_value = m_value;
                break;
            case event_type::drag:
                if( m_dragging )
                {
                    const float scale = std::max( m_doc.scale(), 0.01f );
                    double step = m_options.step;
                    if( input.down( platform::key::shift ) )
                    {
                        step *= 10.0;
                    }
                    if( input.down( platform::key::control ) )
                    {
                        step *= 0.1;
                    }
                    m_drag_value = std::clamp( m_drag_value + static_cast<double>( e.delta.x / scale ) * step, m_options.min, m_options.max );
                    const double next = clamp( m_drag_value );
                    if( next != m_value )
                    {
                        m_value = next;
                        m_changed = true;
                        show();
                    }
                }
                break;
            case event_type::drag_end: m_dragging = false; break;
            default: break;
            }
        }
        if( m_dragging && !m_input.press_target().valid() )
        {
            m_dragging = false;   // 取り消した
        }
        if( m_input.clicked( m_box ) )
        {
            begin_edit();
        }
    }

    // --- dropdown ---

    dropdown::dropdown( document& doc, interaction& input, ui_root& root, node parent, std::vector<std::string> entries, const layout_style& layout )
        : m_doc( doc ), m_input( input ), m_items( std::move( entries ) ), m_menu( root )
    {
        m_doc.add_style_sheet( widgets_style(), style_layer::component );
        m_box = m_doc.create( parent, "ne-dropdown", layout );
        m_doc.edit_visual( m_box ).focusable = true;
        m_label = m_doc.create_text( m_box, "" );
        m_doc.set_classes( m_label, "ne-dropdown-label" );
        m_doc.set_classes( m_doc.create_icon( m_box, "chevron-down" ), "ne-dropdown-arrow" );
        show();
    }

    dropdown::~dropdown()
    {
        m_doc.destroy( m_box );
    }

    void dropdown::show()
    {
        const std::string_view text = m_selected < m_items.size() ? std::string_view( m_items[ m_selected ] ) : std::string_view();
        if( m_doc.text( m_label ) != text )
        {
            m_doc.set_text( m_label, text );
        }
    }

    void dropdown::set_selected( u32 index )
    {
        if( index != m_selected )
        {
            m_selected = index;
            show();
        }
    }

    void dropdown::set_items( std::vector<std::string> entries )
    {
        m_items = std::move( entries );
        show();
    }

    bool dropdown::enabled() const noexcept
    {
        return ( m_doc.state( m_box ) & state_bit::disabled ) == 0;
    }

    void dropdown::set_enabled( bool on )
    {
        if( on == enabled() )
        {
            return;
        }
        if( !on && m_menu.is_open() )
        {
            m_menu.close();
        }
        m_doc.set_state( m_box, state_bit::disabled, !on );
    }

    void dropdown::process()
    {
        m_changed = false;
        if( !enabled() )
        {
            return;
        }
        m_menu.process();
        if( const std::optional<u32> id = m_menu.selected(); id && *id < m_items.size() )
        {
            m_changed = *id != m_selected;
            set_selected( *id );
        }
        if( m_input.clicked( m_box ) && !m_menu.is_open() )
        {
            std::vector<menu_item> entries;
            for( std::size_t i = 0; i < m_items.size(); ++i )
            {
                entries.push_back( menu_item::check( static_cast<u32>( i ), m_items[ i ], i == m_selected ) );
            }
            const rect r = m_doc.bounds( m_box );
            m_menu.open( std::move( entries ), glm::vec2( r.min.x, r.max.y ), input_source::pointer );
        }
    }
}
