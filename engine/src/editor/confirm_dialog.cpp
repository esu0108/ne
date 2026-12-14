#include "confirm_dialog.h"

#include "editor_theme.h"
#include "panel_helpers.h"

#include "ne/ui/draw_list.h"
#include "ne/ui/font_library.h"

namespace ne::editor
{
    namespace
    {
        constexpr std::string_view style = R"nss(
.dialog-backdrop { justify-content: center; align-items: center; background: #00000080; }
.dialog { flex-direction: column; gap: 14px; padding: 20px 22px; width: 440px; background: #1d2027; border: 1px #ffffff24; border-radius: 10px; box-shadow: 0 12px 32px #000000a0; }
.dialog-title { font-size: 15px; font-weight: 600; color: $text; }
.dialog-message { font-size: 13px; color: $text-body; }
.dialog-error { font-size: 12px; color: #f07070; }
.dialog-buttons { flex-direction: row; justify-content: end; gap: 8px; padding-top: 4px; }
.dialog-button { padding: 6px 16px; border-radius: 6px; border: 1px #ffffff2e; cursor: pointer; focusable: true; }
.dialog-button:hover { background: $hover; }
.dialog-button:pressed { background: $hover-soft; }
.dialog-button:focus-visible { border-color: #8fb6ff; }
.dialog-button.primary { background: $accent; border-color: $accent; }
.dialog-button.primary:hover { background: #5f9bff; }
.dialog-button-label { font-size: 13px; color: $text; white-space: nowrap; }
.dialog-hidden { display: none; }
)nss";
    }

    confirm_dialog::confirm_dialog( ui::text_system& text, ui::ui_root& root )
        : m_root( root ), m_doc( text ), m_input( m_doc, { .gamepad_navigation = false } )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_dialog.nss", style );
        ui::layout_style fill;
        fill.width = ui::length::percent( 100.0f );
        fill.height = ui::length::percent( 100.0f );
        m_backdrop = m_doc.create( m_doc.root(), "dialog-backdrop dialog-hidden", fill );
        const ui::node box = m_doc.create( m_backdrop, "dialog" );
        m_title = m_doc.create_text( box, "" );
        m_doc.set_classes( m_title, "dialog-title" );
        m_message = m_doc.create_text( box, "" );
        m_doc.set_classes( m_message, "dialog-message" );
        m_error = m_doc.create_text( box, "" );
        m_doc.set_classes( m_error, "dialog-error dialog-hidden" );
        m_button_row = m_doc.create( box, "dialog-buttons" );
        m_layer = m_root.add_layer( m_doc, m_input, { .order = layer_order, .hit = [ this ]( glm::vec2 ) { return m_open; } } );
    }

    confirm_dialog::~confirm_dialog()
    {
        m_root.remove_layer( m_layer );
    }

    void confirm_dialog::set_fonts( const ui::font_library& fonts )
    {
        m_doc.set_fonts( fonts );
    }

    void confirm_dialog::open( dialog_desc desc )
    {
        m_desc = std::move( desc );
        for( const ui::node b : m_buttons )
        {
            m_doc.destroy( b );
        }
        m_buttons.clear();
        for( u32 i = 0; i < m_desc.buttons.size(); ++i )
        {
            const ui::node b = m_doc.create( m_button_row, i == m_desc.accept ? "dialog-button primary" : "dialog-button" );
            m_doc.set_classes( m_doc.create_text( b, m_desc.buttons[ i ] ), "dialog-button-label" );
            m_buttons.push_back( b );
        }
        m_doc.set_text( m_title, m_desc.title );
        m_doc.set_text( m_message, m_desc.message );
        set_error( {} );
        m_doc.toggle_class( m_backdrop, "dialog-hidden", false );
        m_open = true;
        m_chosen.reset();
        m_root.close_popups();
        m_root.capture_keyboard( m_layer );
        if( m_desc.accept < m_buttons.size() )
        {
            m_input.set_focus( m_buttons[ m_desc.accept ], ui::input_source::keyboard );
        }
    }

    void confirm_dialog::close()
    {
        if( !m_open )
        {
            return;
        }
        m_open = false;
        m_doc.toggle_class( m_backdrop, "dialog-hidden", true );
        m_input.blur();
        m_root.release_keyboard( m_layer );
    }

    void confirm_dialog::set_error( std::string_view message )
    {
        m_doc.set_text( m_error, message );
        m_doc.toggle_class( m_error, "dialog-hidden", message.empty() );
    }

    void confirm_dialog::process()
    {
        m_chosen.reset();
        if( !m_open )
        {
            return;
        }
        m_root.capture_keyboard( m_layer );   // ほかを押しても外さない(モーダル)
        const platform::input_state& frame_input = m_root.input( m_layer );
        m_input.process( frame_input, {}, m_root.delta_time() );
        for( const platform::text_event& t : frame_input.text_events )
        {
            if( t.type != platform::text_event::kind::key )
            {
                continue;
            }
            if( t.pressed_key == platform::key::enter && m_input.focus() == ui::node{} )
            {
                choose( m_desc.accept );   // フォーカスが無ければ accept(フォーカスのあるボタンは interaction が押す)
                return;
            }
            if( t.pressed_key == platform::key::escape )
            {
                choose( m_desc.cancel );
                return;
            }
        }
        for( u32 i = 0; i < m_buttons.size(); ++i )
        {
            if( m_input.clicked( m_buttons[ i ] ) )
            {
                choose( i );
                return;
            }
        }
    }

    void confirm_dialog::choose( u32 index )
    {
        if( index >= m_buttons.size() )
        {
            return;
        }
        m_chosen = index;
        close();
    }

    void confirm_dialog::end_frame( glm::vec2 viewport, float scale )
    {
        m_doc.update( viewport, scale, m_root.delta_time() );
    }

    void confirm_dialog::paint( ui::draw_list& list ) const
    {
        if( m_open )
        {
            m_doc.paint( list );
        }
    }
}
