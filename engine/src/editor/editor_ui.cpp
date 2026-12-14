#include "editor_ui.h"

#include "ne/platform/clipboard.h"
#include "ne/platform/platform.h"
#include "ne/platform/window.h"
#include "ne/ui/render_feature.h"

#include <algorithm>

namespace ne::editor
{
    const text_catalog& prepare_texts( text_catalog& texts, const user_settings& settings )
    {
        add_editor_texts( texts );
        texts.set_language( effective_language( settings, platform::ui_language() ) );
        return texts;
    }

    std::string editor_ui::system_clipboard::text() { return platform::clipboard_text(); }
    void editor_ui::system_clipboard::set_text( std::string_view utf8 ) { (void)platform::set_clipboard_text( utf8 ); }

    editor_ui::editor_ui( job::scheduler& jobs, user_settings initial )
        : m_settings( std::move( initial ) ),
          m_fonts( jobs, "ne.editor", m_settings.language ),
          m_shell( m_text, prepare_texts( m_texts, m_settings ), user_settings_path().parent_path() / "editor_layout.txt" ),
          m_dialog( m_text, m_shell.root() )
    {
        m_shell.set_fonts( m_fonts.library() );   // 読み終わって足すと並べ直す
        m_dialog.set_fonts( m_fonts.library() );
    }

    float editor_ui::scale( const platform::window& window ) const { return window.dpi_scale() * m_settings.ui_scale; }

    glm::vec2 editor_ui::viewport( const platform::window& window )
    {
        const auto size = window.client_size();
        return { static_cast<float>( std::max( size.width, 1u ) ), static_cast<float>( std::max( size.height, 1u ) ) };
    }

    void editor_ui::begin_frame( const app::frame_context& frame )
    {
        m_shell.begin_frame( frame.input, frame.delta_time );
        m_dialog.process();   // 開いていれば、ほかの UI にはポインタもキーも届かない
    }

    void editor_ui::order_input( app::frame_context& frame )
    {
        frame.focus.add( m_dialog.input() );
        frame.focus.add( m_shell.root().popup_interaction() );
        frame.focus.add( m_shell.bar_input() );
        frame.focus.add( m_shell.input() );
    }

    void editor_ui::finish_frame( app::frame_context& frame, platform::window& window )
    {
        const glm::vec2 size = viewport( window );
        const float ui_scale = scale( window );
        m_dialog.end_frame( size, ui_scale );
        m_shell.end_frame( size, ui_scale, { .maximized = window.maximized(), .active = window.active() } );
        window.set_title_bar_layout( m_shell.title_bar_layout() );
        ui::draw_list& list = m_lists[ frame.packet_index ];
        list.clear();
        m_shell.paint( list );
        m_shell.paint_overlay( list );
        m_dialog.paint( list );   // 一番手前
        frame.packet.parameters.set( ui::ui_overlay{ &list } );
        // 必要なときだけ描く: 画面の UI の中身が変わったときだけ(テクスチャのビューはそれぞれが決める)
        const u64 ui_hash = list.content_hash();
        frame.packet.changed = ui_hash != m_ui_hash;
        m_ui_hash = ui_hash;
    }
}
