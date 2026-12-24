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
                .ne-radio-group { flex-direction: column; gap: 8px; }
                .ne-radio { flex-direction: row; align-items: center; gap: 6px; cursor: pointer; }
                .ne-radio-circle { width: 14px; height: 14px; border-radius: 7px; border: 1px #ffffff40; background: #0f1115;
                                   justify-content: center; align-items: center; flex-shrink: 0; }
                .ne-radio-dot { width: 6px; height: 6px; border-radius: 3px; background: #ffffff; transform: scale( 0 ); transition: transform 0.1s ease-out; }
                .ne-radio-label { font-size: 12px; white-space: nowrap; }
                .ne-radio:enabled:hover .ne-radio-circle { border-color: #ffffff70; }
                .ne-radio.checked .ne-radio-circle { background: #4c8dff; border-color: #4c8dff; }
                .ne-radio.checked .ne-radio-dot { transform: scale( 1 ); }
                .ne-radio:focus-visible .ne-radio-circle { box-shadow: 0 0 0 2px #4c8dff80; }
                .ne-radio:disabled { opacity: 0.4; cursor: default; }
                .ne-tabs { flex-direction: column; }
                .ne-tab-bar { flex-direction: row; gap: 2px; border-bottom: 1px #ffffff1f; flex-shrink: 0; }
                .ne-tab { padding: 7px 14px; margin-bottom: -1px; border-bottom: 2px #ffffff00; border-radius: 4px 4px 0 0; cursor: pointer;
                          transition: background 0.12s, border-color 0.12s; }
                .ne-tab-label { font-size: 13px; color: #9aa1ad; white-space: nowrap; }
                .ne-tab:enabled:hover { background: #ffffff0f; }
                .ne-tab.selected { border-color: #4c8dff; }
                .ne-tab.selected .ne-tab-label { color: #ffffffee; }
                .ne-tab:focus-visible { background: #4c8dff40; }
                .ne-tab:disabled { opacity: 0.4; cursor: default; }
                .ne-tab-page { display: none; flex-direction: column; flex-grow: 1; min-height: 0; padding: 12px 0 0; }
                .ne-tab-page.selected { display: flex; }
                .ne-dialog-back { display: none; justify-content: center; align-items: center; padding: 24px; background: #00000080; }
                .ne-dialog-back.open { display: flex; animation: ne-dialog-back-in 0.12s; }
                .ne-dialog { flex-direction: column; gap: 14px; padding: 20px 22px; width: min( 440px, 100% ); background: #1d2027; border: 1px #ffffff24;
                             border-radius: 10px; box-shadow: 0 12px 32px #000000a0; }
                .ne-dialog-back.open .ne-dialog { animation: ne-dialog-in 0.16s ease-out; }
                .ne-dialog-title { font-size: 15px; font-weight: 600; color: #ffffffee; }
                .ne-dialog-message { font-size: 13px; line-height: 1.5; color: #d4d8e0; }
                .ne-dialog-error { font-size: 12px; color: #f07070; display: none; }
                .ne-dialog-error.shown { display: flex; }
                .ne-dialog-buttons { flex-direction: row; flex-wrap: wrap; justify-content: end; gap: 8px; padding-top: 4px; }
                .ne-dialog-button { padding: 6px 16px; border-radius: 6px; border: 1px #ffffff2e; cursor: pointer; }
                .ne-dialog-button:hover { background: #ffffff1a; }
                .ne-dialog-button:pressed { background: #ffffff0f; }
                .ne-dialog-button.primary { background: #4c8dff; border-color: #4c8dff; }
                .ne-dialog-button.primary:hover { background: #5f9bff; }
                .ne-dialog-button:focus-visible { border-color: #ffffff; box-shadow: 0 0 0 2px #4c8dff80; }
                .ne-dialog-button-label { font-size: 13px; color: #ffffffee; white-space: nowrap; }
                @keyframes ne-dialog-back-in { from { opacity: 0; } }
                @keyframes ne-dialog-in { from { transform: scale( 0.96 ); } }
                .ne-text-field-placeholder { color: #ffffff59; display: none; }
                .ne-text-field.empty .ne-text-field-placeholder { display: flex; }
                .ne-number { flex-direction: row; align-items: center; height: 22px; padding: 0 6px; gap: 4px; border-radius: 4px;
                             background: #0f1115; border: 1px #2a2e37; cursor: ew-resize; draggable: true; min-width: 0;
                             font-size: 12px; color: #d4d8e0; selection-color: #4c8dff66; }
                .ne-number:enabled:hover { border-color: #3a404c; }
                .ne-number:focus-visible, .ne-dropdown:focus-visible { border-color: #4c8dff; }
                .ne-checkbox:focus-visible .ne-checkbox-box { box-shadow: 0 0 0 2px #4c8dff80; }
                .ne-number.editing { border-color: #4c8dff; cursor: text; }
                .ne-number-label { font-size: 11px; color: #8d93a1; white-space: nowrap; flex-shrink: 0; }
                .ne-number-value { white-space: nowrap; flex-grow: 1; flex-shrink: 1; min-width: 0; overflow: hidden; }
                .ne-number.editing .ne-number-value { display: none; }
                .ne-number-field { flex-grow: 1; min-width: 0; align-self: stretch; display: none; }
                .ne-number.editing .ne-number-field { display: flex; }
                .ne-text-field:disabled { opacity: 0.4; }
                .ne-number:disabled { opacity: 0.4; cursor: default; draggable: false; }
                .ne-dropdown { flex-direction: row; align-items: center; height: 22px; padding: 0 6px 0 8px; gap: 4px; border-radius: 4px;
                               background: #0f1115; border: 1px #2a2e37; cursor: pointer; min-width: 0; }
                .ne-dropdown:enabled:hover { border-color: #3a404c; }
                .ne-dropdown-label { font-size: 12px; color: #d4d8e0; white-space: nowrap; flex-grow: 1; flex-shrink: 1; min-width: 0; overflow: hidden; }
                .ne-dropdown-arrow { width: 11px; height: 11px; color: #8d93a1; flex-shrink: 0; }
                .ne-dropdown:disabled { opacity: 0.4; cursor: default; }
                .ne-slider { flex-direction: row; align-items: center; height: 22px; padding: 0 7px; border-radius: 4px; cursor: pointer; min-width: 0; }
                .ne-slider-track { flex-grow: 1; height: 4px; border-radius: 2px; background: #ffffff26; }
                .ne-slider-fill { border-radius: 2px; background: #4c8dff; }
                .ne-slider-thumb { width: 14px; height: 14px; border-radius: 7px; background: #e6e8eb; }
                .ne-slider:enabled:hover .ne-slider-thumb { background: #ffffff; }
                .ne-slider.dragging .ne-slider-thumb { background: #ffffff; }
                .ne-slider:focus-visible .ne-slider-thumb { box-shadow: 0 0 0 2px #4c8dff; }
                .ne-slider:disabled { opacity: 0.4; cursor: default; }
                .ne-progress { height: 6px; border-radius: 3px; background: #ffffff26; overflow: hidden; }
                .ne-progress-fill { border-radius: 3px; background: #4c8dff; }
                .ne-tooltip { max-width: 320px; padding: 5px 8px; border-radius: 4px; background: #1c2027; border: 1px #ffffff26;
                              box-shadow: 0 4px 12px #00000080; animation: ne-tooltip-in 0.1s; }
                .ne-tooltip-text { font-size: 12px; line-height: 1.5; color: #d4d8e0; }
                @keyframes ne-tooltip-in { from { opacity: 0; } }
            )nss",
                                                  "<ui::widgets>" );
        return builtin_sheet.sheet;
    }

    namespace
    {
        // このフレームの box(か子孫)のクリック(どの入力で押したかを見る)。無ければ nullptr
        const event* click_on( const document& doc, const interaction& input, node box ) noexcept
        {
            for( const event& e : input.events() )
            {
                if( e.type == event_type::click && doc.within( e.target, box ) && !input.handled( e ) )
                {
                    return &e;
                }
            }
            return nullptr;
        }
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
        return m_doc.enabled( m_box );
    }

    void checkbox::set_enabled( bool on )
    {
        m_doc.set_enabled( m_box, on );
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

    // --- radio_group ---

    radio_group::radio_group( document& doc, interaction& input, node parent, std::span<const std::string> labels, u32 selected, const layout_style& layout )
        : m_doc( doc ), m_input( input ), m_item_enabled( labels.size(), true ), m_selected( selected )
    {
        m_doc.add_style_sheet( widgets_style(), style_layer::component );
        m_box = m_doc.create( parent, "ne-radio-group", layout );
        for( u32 i = 0; i < labels.size(); ++i )
        {
            const node n = m_items.emplace_back( m_doc.create( m_box, i == selected ? "ne-radio checked" : "ne-radio" ) );
            m_doc.edit_visual( n ).focusable = true;
            m_doc.create( m_doc.create( n, "ne-radio-circle" ), "ne-radio-dot" );
            m_doc.set_classes( m_doc.create_text( n, labels[ i ] ), "ne-radio-label" );
        }
    }

    radio_group::radio_group( document& doc, interaction& input, node parent, std::initializer_list<std::string> labels, u32 selected, const layout_style& layout )
        : radio_group( doc, input, parent, std::span( labels.begin(), labels.size() ), selected, layout )
    {
    }

    radio_group::~radio_group()
    {
        m_doc.destroy( m_box );
    }

    void radio_group::set_selected( u32 index )
    {
        if( index != m_selected )
        {
            m_selected = index;
            for( u32 i = 0; i < m_items.size(); ++i )
            {
                m_doc.toggle_class( m_items[ i ], "checked", i == index );
            }
        }
    }

    bool radio_group::enabled() const noexcept
    {
        return m_doc.enabled( m_box );
    }

    void radio_group::set_enabled( bool on )
    {
        if( on == enabled() )
        {
            return;
        }
        m_doc.set_enabled( m_box, on );
        for( std::size_t i = 0; i < m_items.size(); ++i )
        {
            show_enabled( i );
        }
    }

    void radio_group::set_item_enabled( u32 index, bool on )
    {
        if( index < m_items.size() )
        {
            m_item_enabled[ index ] = on;
            show_enabled( index );
        }
    }

    void radio_group::show_enabled( std::size_t index )
    {
        m_doc.set_enabled( m_items[ index ], enabled() && m_item_enabled[ index ] );
    }

    void radio_group::process()
    {
        m_changed = false;
        for( u32 i = 0; i < m_items.size(); ++i )
        {
            if( i != m_selected && enabled() && m_item_enabled[ i ] && m_input.clicked( m_items[ i ] ) )
            {
                set_selected( i );
                m_changed = true;
                return;
            }
        }
    }

    // --- tabs ---

    tabs::tabs( document& doc, interaction& input, node parent, std::span<const std::string> labels, u32 selected, const layout_style& layout )
        : m_doc( doc ), m_input( input ), m_selected( selected < labels.size() ? selected : 0 )
    {
        m_doc.add_style_sheet( widgets_style(), style_layer::component );
        m_box = m_doc.create( parent, "ne-tabs", layout );
        const node bar = m_doc.create( m_box, "ne-tab-bar" );
        for( u32 i = 0; i < labels.size(); ++i )
        {
            entry& e = m_pages.emplace_back();
            e.tab = m_doc.create( bar, i == m_selected ? "ne-tab selected" : "ne-tab" );
            m_doc.edit_visual( e.tab ).focusable = true;
            e.label = m_doc.create_text( e.tab, labels[ i ] );
            m_doc.set_classes( e.label, "ne-tab-label" );
            e.page = m_doc.create( m_box, i == m_selected ? "ne-tab-page selected" : "ne-tab-page" );
        }
    }

    tabs::tabs( document& doc, interaction& input, node parent, std::initializer_list<std::string> labels, u32 selected, const layout_style& layout )
        : tabs( doc, input, parent, std::span( labels.begin(), labels.size() ), selected, layout )
    {
    }

    tabs::~tabs()
    {
        m_doc.destroy( m_box );
    }

    void tabs::set_selected( u32 index )
    {
        if( index >= m_pages.size() || index == m_selected )
        {
            return;
        }
        // 隠れるページの中を選んでいたら、新しい見出しへ移す(見えない要素を選んだままにしない)
        if( m_input.focus_within( m_pages[ m_selected ].page ) )
        {
            m_input.set_focus( m_pages[ index ].tab, m_input.focus_visible() ? input_source::keyboard : input_source::pointer );
        }
        for( const u32 i : { m_selected, index } )
        {
            m_doc.toggle_class( m_pages[ i ].tab, "selected", i == index );
            m_doc.toggle_class( m_pages[ i ].page, "selected", i == index );
        }
        m_selected = index;
    }

    void tabs::set_label( u32 index, std::string_view label )
    {
        if( index < m_pages.size() )
        {
            m_doc.set_text( m_pages[ index ].label, label );
        }
    }

    bool tabs::tab_enabled( u32 index ) const noexcept
    {
        return index < m_pages.size() && m_doc.enabled( m_pages[ index ].tab );
    }

    void tabs::set_tab_enabled( u32 index, bool on )
    {
        if( index < m_pages.size() )
        {
            m_pages[ index ].enabled = on;
            show_enabled( m_pages[ index ] );
        }
    }

    void tabs::set_enabled( bool on )
    {
        m_enabled = on;
        for( const entry& e : m_pages )
        {
            show_enabled( e );
        }
    }

    void tabs::show_enabled( const entry& e )
    {
        m_doc.set_enabled( e.tab, m_enabled && e.enabled );
    }

    void tabs::step( int direction )
    {
        const u32 count = page_count();
        for( u32 i = 1; direction != 0 && i < count; ++i )
        {
            const u32 next = ( m_selected + ( direction > 0 ? i : count - i ) ) % count;
            if( tab_enabled( next ) )
            {
                set_selected( next );
                m_changed = true;
                return;
            }
        }
    }

    void tabs::process()
    {
        m_changed = false;
        for( u32 i = 0; i < m_pages.size(); ++i )
        {
            if( i != m_selected && tab_enabled( i ) && m_input.clicked( m_pages[ i ].tab ) )
            {
                set_selected( i );
                m_changed = true;
                return;
            }
        }
    }

    // --- number_field ---

    number_field::number_field( document& doc, interaction& input, node parent, const number_field_options& options, const layout_style& layout )
        : m_doc( doc ), m_input( input ), m_options( options )
    {
        m_doc.add_style_sheet( widgets_style(), style_layer::component );
        m_box = m_doc.create( parent, "ne-number", layout );
        visual_style& look = m_doc.edit_visual( m_box );
        look.focusable = true;
        look.adjustable = true;
        if( !m_options.label.empty() )
        {
            m_doc.set_classes( m_doc.create_text( m_box, m_options.label ), "ne-number-label" );
        }
        m_value_text = m_doc.create_text( m_box, "" );
        m_doc.set_classes( m_value_text, "ne-number-value" );
        text_field_options field_options;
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
        return m_doc.enabled( m_box );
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
        m_doc.set_enabled( m_box, on );
        m_doc.edit_visual( m_box ).adjustable = on;   // 止めている間は、左右の方向でフォーカスを移す
    }

    // 人が変えた値にする
    void number_field::change( double number )
    {
        const double next = clamp( number );
        if( next != m_value )
        {
            m_value = next;
            m_changed = true;
        }
    }

    double number_field::key_step() const noexcept
    {
        if( m_options.key_step > 0.0 )
        {
            return m_options.key_step;
        }
        return std::max( m_options.step, m_options.integer ? 1.0 : std::pow( 10.0, -std::max( m_options.decimals, 0 ) ) );
    }

    void number_field::begin_edit( bool return_focus )
    {
        m_editing = true;
        m_return_focus = return_focus;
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
            if( m_return_focus )
            {
                m_input.set_focus( m_box, input_source::keyboard );
            }
            else
            {
                m_input.blur();
            }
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
                change( parsed );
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
            else if( input.pressed( platform::key::escape ) || m_input.cancelled() )
            {
                end_edit( false );
                for( const event& e : m_input.events() )
                {
                    if( e.type == event_type::cancel )
                    {
                        m_input.handle( e );   // 打ち込みをやめるだけで、後ろの画面は閉じない
                    }
                }
            }
            else if( m_focus_seen && !m_field->focused() )
            {
                end_edit( true );   // 外を押した
            }
            return;
        }
        // ドラッグと左右のキーで変える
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
                    change( m_drag_value );
                    show();
                }
                break;
            case event_type::drag_end: m_dragging = false; break;
            case event_type::adjust:
                change( m_value + key_step() * ( input.down( platform::key::shift ) ? 10.0 : 1.0 ) * static_cast<double>( e.delta.x ) );
                show();
                break;
            default: break;
            }
        }
        if( m_dragging && !m_input.press_target().valid() )
        {
            m_dragging = false;   // 取り消した
        }
        // ゲームパッドだけでは文字を打てないので、決定のボタンでは打ち込みに入らない
        if( const event* click = click_on( m_doc, m_input, m_box ); click && click->source != input_source::gamepad )
        {
            begin_edit( click->source == input_source::keyboard );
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
        return m_doc.enabled( m_box );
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
        m_doc.set_enabled( m_box, on );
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
        if( const event* click = click_on( m_doc, m_input, m_box ); click && !m_menu.is_open() )
        {
            std::vector<menu_item> entries;
            for( std::size_t i = 0; i < m_items.size(); ++i )
            {
                entries.push_back( menu_item::check( static_cast<u32>( i ), m_items[ i ], i == m_selected ) );
            }
            const rect r = m_doc.screen_transform( m_box ).apply( m_doc.bounds( m_box ) );
            m_menu.open( std::move( entries ), glm::vec2( r.min.x, r.max.y ), click->source, r );   // 下に入らなければ、dropdown の上に出す
            if( click->source != input_source::pointer )
            {
                m_menu.set_active_item( m_selected );
            }
        }
    }

    // --- slider ---

    slider::slider( document& doc, interaction& input, node parent, const slider_options& options, const layout_style& layout )
        : m_doc( doc ), m_input( input ), m_options( options ), m_value( options.min )
    {
        m_doc.add_style_sheet( widgets_style(), style_layer::component );
        m_box = m_doc.create( parent, "ne-slider", layout );
        visual_style& look = m_doc.edit_visual( m_box );
        look.focusable = true;
        look.adjustable = true;
        m_track = m_doc.create( m_box, "ne-slider-track" );
        layout_style fill;
        fill.position = position::absolute;
        fill.height = length::percent( 100.0f );
        m_fill = m_doc.create( m_track, "ne-slider-fill", fill );
        // つまみは中心を値の位置に合わせる(溝の高さに依らず真ん中)
        layout_style thumb;
        thumb.position = position::absolute;
        thumb.inset.top = offset_length::percent( 50.0f );
        visual_style centered;
        centered.transform.translate = { offset_length::percent( -50.0f ), offset_length::percent( -50.0f ) };
        m_thumb = m_doc.create( m_track, "ne-slider-thumb", thumb, centered );
        show();
    }

    slider::~slider()
    {
        m_doc.destroy( m_box );
    }

    void slider::show()
    {
        const double range = m_options.max - m_options.min;
        const float percent = range > 0.0 ? static_cast<float>( ( m_value - m_options.min ) / range * 100.0 ) : 0.0f;
        m_doc.edit_layout( m_fill ).width = length::percent( percent );
        m_doc.edit_layout( m_thumb ).inset.left = offset_length::percent( percent );
    }

    void slider::set_value( double number )
    {
        const double next = std::clamp( number, m_options.min, std::max( m_options.min, m_options.max ) );
        if( next != m_value && !m_dragging )
        {
            m_value = next;
            show();
        }
    }

    void slider::set_range( double min, double max )
    {
        m_options.min = min;
        m_options.max = std::max( min, max );
        m_value = std::clamp( m_value, m_options.min, m_options.max );
        show();
    }

    bool slider::enabled() const noexcept
    {
        return m_doc.enabled( m_box );
    }

    void slider::set_enabled( bool on )
    {
        if( on == enabled() )
        {
            return;
        }
        if( !on )
        {
            drag( false );
        }
        m_doc.set_enabled( m_box, on );
        m_doc.edit_visual( m_box ).adjustable = on;   // 止めている間は、左右の方向でフォーカスを移す
    }

    double slider::value_at( float x ) const noexcept
    {
        const rect track = m_doc.screen_transform( m_track ).apply( m_doc.bounds( m_track ) );
        if( track.width() <= 0.0f )
        {
            return m_value;
        }
        const double ratio = std::clamp( ( x - track.min.x ) / track.width(), 0.0f, 1.0f );
        return m_options.min + ( m_options.max - m_options.min ) * ratio;
    }

    // 人が変えた値にする(刻みに合わせて範囲に収める)
    void slider::change( double number )
    {
        if( m_options.step > 0.0 )
        {
            number = m_options.min + std::round( ( number - m_options.min ) / m_options.step ) * m_options.step;
        }
        number = std::clamp( number, m_options.min, std::max( m_options.min, m_options.max ) );
        if( number != m_value )
        {
            m_value = number;
            m_changed = true;
            show();
        }
    }

    void slider::drag( bool on )
    {
        if( on != m_dragging )
        {
            m_dragging = on;
            m_doc.toggle_class( m_box, "dragging", on );
        }
    }

    void slider::process()
    {
        m_changed = false;
        if( !enabled() )
        {
            return;
        }
        const double key_step = m_options.key_step > 0.0 ? m_options.key_step
                                : m_options.step > 0.0  ? m_options.step
                                                         : ( m_options.max - m_options.min ) / 20.0;
        // 押した・離した位置はイベントから読む(1 フレームの中で押して離しても効く)
        for( const event& e : m_input.events() )
        {
            const bool inside = m_doc.within( e.target, m_box );
            const bool left = e.button == platform::mouse_button::left;
            if( e.type == event_type::press && left && inside )
            {
                drag( true );
                change( value_at( e.position.x ) );
            }
            else if( e.type == event_type::release && left && m_dragging )
            {
                change( value_at( e.position.x ) );
                drag( false );
            }
            else if( e.type == event_type::adjust && inside )
            {
                change( m_value + key_step * static_cast<double>( e.delta.x ) );
            }
        }
        if( !m_dragging )
        {
            return;
        }
        if( m_doc.within( m_input.press_target(), m_box ) )
        {
            change( value_at( m_input.frame_input().cursor.x ) );
        }
        else
        {
            drag( false );   // 取り消した
        }
    }

    // --- progress_bar ---

    progress_bar::progress_bar( document& doc, node parent, const layout_style& layout ) : m_doc( doc )
    {
        m_doc.add_style_sheet( widgets_style(), style_layer::component );
        m_box = m_doc.create( parent, "ne-progress", layout );
        layout_style fill;
        fill.width = length::percent( 0.0f );
        m_fill = m_doc.create( m_box, "ne-progress-fill", fill );
    }

    progress_bar::~progress_bar()
    {
        m_doc.destroy( m_box );
    }

    void progress_bar::set_value( float fraction )
    {
        const float next = std::clamp( fraction, 0.0f, 1.0f );
        if( next != m_value )
        {
            m_value = next;
            m_doc.edit_layout( m_fill ).width = length::percent( next * 100.0f );
        }
    }
}
