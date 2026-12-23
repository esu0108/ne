#include "confirm_dialog.h"

#include "editor_theme.h"
#include "panel_helpers.h"

#include "ne/ui/draw_list.h"
#include "ne/ui/font_library.h"

namespace ne::editor
{
    namespace
    {
        // 組み込みの見た目(ne/ui/confirm_dialog.h)を、エディタの色に合わせる
        constexpr std::string_view style = R"nss(
.ne-dialog-title { color: $text; }
.ne-dialog-message { color: $text-body; }
.ne-dialog-button:hover { background: $hover; }
.ne-dialog-button:pressed { background: $hover-soft; }
.ne-dialog-button.primary { background: $accent; border-color: $accent; }
.ne-dialog-button.primary:hover { background: #5f9bff; }
.ne-dialog-button-label { color: $text; }
)nss";
    }

    confirm_dialog::confirm_dialog( ui::text_system& text, ui::ui_root& root )
        : m_root( root ), m_doc( text ), m_input( m_doc, { .gamepad_navigation = false } ), m_dialog( m_doc, m_input )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_dialog.nss", style );
        m_layer = m_root.add_layer( m_doc, m_input, { .order = layer_order, .hit = [ this ]( glm::vec2 ) { return is_open(); } } );
    }

    confirm_dialog::~confirm_dialog()
    {
        m_root.remove_layer( m_layer );
    }

    void confirm_dialog::set_fonts( const ui::font_library& fonts )
    {
        m_doc.set_fonts( fonts );
    }

    void confirm_dialog::open( const dialog_desc& desc )
    {
        m_dialog.open( desc );
        m_root.close_popups();
        m_root.capture_keyboard( m_layer );
    }

    void confirm_dialog::close()
    {
        if( is_open() )
        {
            m_dialog.close();
            m_root.release_keyboard( m_layer );
        }
    }

    void confirm_dialog::process()
    {
        if( is_open() )
        {
            m_root.capture_keyboard( m_layer );   // ほかを押しても外さない(モーダル)
            m_input.process( m_root.input( m_layer ), {}, m_root.delta_time() );
        }
        m_dialog.process();
        if( chosen() )
        {
            m_root.release_keyboard( m_layer );
        }
    }

    void confirm_dialog::end_frame( glm::vec2 viewport, float scale )
    {
        m_doc.update( viewport, scale, m_root.delta_time() );
    }

    void confirm_dialog::paint( ui::draw_list& list ) const
    {
        if( is_open() )
        {
            m_doc.paint( list );
        }
    }
}
