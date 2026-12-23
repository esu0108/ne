#include "ne/ui/confirm_dialog.h"

#include "ne/ui/widgets.h"

#include "ui/stacking_order.h"

namespace ne::ui
{
    confirm_dialog::confirm_dialog( document& doc, interaction& input ) : m_doc( doc ), m_input( input )
    {
        m_doc.add_style_sheet( widgets_style(), style_layer::component );
        layout_style whole;
        whole.position = position::absolute;
        whole.inset_specified = { true, true, true, true };   // 画面全体を覆う
        visual_style front;
        front.z_index = dialog_z_index;
        m_back = m_doc.create( m_doc.root(), "ne-dialog-back", whole, front );
        const node window = m_doc.create( m_back, "ne-dialog" );
        const auto add_text = [ & ]( std::string_view name ) {
            const node n = m_doc.create_text( window, {} );
            m_doc.set_classes( n, name );
            return n;
        };
        m_title = add_text( "ne-dialog-title" );
        m_message = add_text( "ne-dialog-message" );
        m_error = add_text( "ne-dialog-error" );
        m_button_row = m_doc.create( window, "ne-dialog-buttons" );
    }

    confirm_dialog::~confirm_dialog()
    {
        close();
        m_doc.destroy( m_back );
    }

    void confirm_dialog::show_text( node text, std::string_view content )
    {
        m_doc.set_text( text, content );
        m_doc.edit_layout( text ).display = content.empty() ? display::none : display::flex;
    }

    void confirm_dialog::open( const confirm_dialog_desc& desc )
    {
        for( const node b : m_buttons )
        {
            m_doc.destroy( b );
        }
        m_buttons.clear();
        for( u32 i = 0; i < desc.buttons.size(); ++i )
        {
            const node b = m_buttons.emplace_back( m_doc.create( m_button_row, i == desc.accept ? "ne-dialog-button primary" : "ne-dialog-button" ) );
            m_doc.edit_visual( b ).focusable = true;
            m_doc.set_classes( m_doc.create_text( b, desc.buttons[ i ] ), "ne-dialog-button-label" );
        }
        show_text( m_title, desc.title );
        show_text( m_message, desc.message );
        set_error( {} );
        m_accept = desc.accept;
        m_cancel = desc.cancel;
        m_chosen.reset();
        if( !m_open )
        {
            m_open = true;
            m_previous_scope = m_input.focus_scope();
            m_previous_focus = m_input.focus();
            m_previous_focus_visible = m_input.focus_visible();
            m_input.set_focus_scope( m_back );
            m_doc.add_class( m_back, "open" );
        }
        m_input.set_focus( button( desc.focus.value_or( desc.accept ) ), input_source::keyboard );
    }

    void confirm_dialog::close()
    {
        if( !m_open )
        {
            return;
        }
        m_open = false;
        m_doc.remove_class( m_back, "open" );
        m_input.set_focus_scope( m_previous_scope );
        m_input.set_focus( m_previous_focus, m_previous_focus_visible ? input_source::keyboard : input_source::pointer );
    }

    void confirm_dialog::set_error( std::string_view message )
    {
        m_doc.set_text( m_error, message );
        m_doc.toggle_class( m_error, "shown", !message.empty() );
    }

    // このフレームに押されたボタン(戻る操作は cancel のボタン)
    std::optional<u32> confirm_dialog::pressed_button()
    {
        for( const event& e : m_input.events() )
        {
            if( e.type == event_type::cancel && !m_input.handled( e ) )
            {
                m_input.handle( e );   // 後ろの画面が、同じ操作で一緒に閉じないように
                return m_cancel;
            }
        }
        for( u32 i = 0; i < m_buttons.size(); ++i )
        {
            if( m_input.clicked( m_buttons[ i ] ) )
            {
                return i;
            }
        }
        // 選んでいる要素が無くなっていても、Enter は accept
        return !m_input.focus().valid() && m_input.frame_input().pressed( platform::key::enter ) ? std::optional( m_accept ) : std::nullopt;
    }

    void confirm_dialog::process()
    {
        m_chosen.reset();
        if( !m_open || m_input.focus_scope() != m_back )
        {
            return;   // 上に別の窓が開いている
        }
        if( const std::optional<u32> index = pressed_button(); index && *index < m_buttons.size() )
        {
            close();
            m_chosen = index;
        }
    }
}
