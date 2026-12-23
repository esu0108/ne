#include "language_picker.h"
#include "launcher_view.h"

#include "ne/core/language_catalog.h"
#include "ne/platform/input.h"

#include <algorithm>
#include <format>

namespace launcher
{
    namespace ui = ne::ui;

    namespace
    {
        constexpr float popup_gap = 6.0f;       // ボタンと一覧の間(論理ピクセル)
        constexpr float popup_width = 420.0f;   // 一覧の幅(論理ピクセル。画面より広ければ縮める)
    }

    language_picker::language_picker( ui::document& doc, ui::interaction& input, ui::ui_root& root, const ui::markup& markup,
                                      ui::node container, ne::ui::document_localizer& popup_localizer, std::vector<std::string> initial,
                                      std::string_view search_placeholder, ui::clipboard* board )
        : m_doc( doc ),
          m_input( input ),
          m_root( root ),
          m_popup_doc( root.popup_document() ),
          m_markup( markup ),
          m_popup_localizer( popup_localizer ),
          m_placeholder( search_placeholder ),
          m_board( board )
    {
        m_root.add_popup( *this );
        m_view = m_markup.instantiate_template( "language-picker", m_doc, container );
        m_chips = m_view.find( "chips" );
        m_add = m_view.find( "add" );
        for( const std::string& tag : initial )
        {
            if( const ne::catalog_language* language = ne::find_catalog_language( tag );
                language && std::ranges::find( m_languages, language->tag ) == m_languages.end() )
            {
                m_languages.emplace_back( language->tag );
            }
        }
        rebuild_chips();
    }

    language_picker::~language_picker()
    {
        close();
        m_root.remove_popup( *this );
    }

    void language_picker::process()
    {
        m_changed = false;
        const bool dismissed = std::exchange( m_dismissed, false );
        if( m_search )
        {
            m_search->process();   // 一覧(ポップアップのレイヤー)の interaction の入力で
        }
        if( m_input.clicked( m_add ) && !dismissed )
        {
            is_open() ? close() : open();
        }
        for( std::size_t i = 0; i < m_chip_views.size(); ++i )
        {
            if( m_input.clicked( m_chip_views[ i ].root ) )
            {
                remove( i );
                return;   // 要素を作り直した
            }
        }
        if( !is_open() )
        {
            return;
        }
        if( escape_pressed() )
        {
            close();
            return;
        }
        if( m_search->changed() )
        {
            rebuild_rows();
        }
        if( m_search->submitted() && !m_rows.empty() )
        {
            add( std::string( m_rows.front().tag ) );
            return;
        }
        for( const item& r : m_rows )
        {
            if( m_root.popup_interaction().clicked( r.root ) )
            {
                add( std::string( r.tag ) );   // 足すと一覧を作り直すのでコピーする
                return;
            }
        }
    }

    void language_picker::place( glm::vec2 viewport, float scale )
    {
        if( !is_open() )
        {
            return;
        }
        if( !m_doc.displayed( m_add ) )   // ページを離れた
        {
            close();
            return;
        }
        // 下を優先し、下が狭くて上の方が広ければ上に。高さは置いた側の空きまで(はみ出す分は一覧の中をスクロール)
        constexpr float margin = 8.0f;          // 画面の端からの空き(論理ピクセル)
        constexpr float preferred_room = 220.0f;   // 下にこれだけあれば下に置く
        const ui::rect button = m_doc.bounds( m_add );   // 物理ピクセル
        const glm::vec2 screen = viewport / scale;
        const float width = std::max( std::min( popup_width, screen.x - margin * 2.0f ), 0.0f );
        const float left = std::clamp( button.min.x / scale, margin, std::max( screen.x - width - margin, margin ) );
        const float room_below = std::max( screen.y - margin - ( button.max.y / scale + popup_gap ), 0.0f );
        const float room_above = std::max( button.min.y / scale - popup_gap - margin, 0.0f );
        const bool above = room_below < preferred_room && room_above > room_below;
        const float max_height = above ? room_above : room_below;
        // 上に置くときは下端をボタンに合わせる(一覧の高さによらないので、開いたフレームから正しい位置に出る)
        const ui::offset_edges inset = above ? ui::offset_edges{ left, 0.0f, 0.0f, screen.y - ( button.min.y / scale - popup_gap ) }
                                             : ui::offset_edges{ left, button.max.y / scale + popup_gap, 0.0f, 0.0f };

        const ui::layout_style& now = m_popup_doc.layout( m_popup );
        if( now.inset != inset || now.inset_specified.bottom != above || now.width != ui::length::px( width ) || now.max_height != ui::length::px( max_height ) )
        {
            ui::layout_style& l = m_popup_doc.edit_layout( m_popup );
            l.inset = inset;
            l.inset_specified.bottom = above;   // 上に置くときは下端を基準にする
            l.width = ui::length::px( width );
            l.max_height = ui::length::px( max_height );
        }
    }

    void language_picker::open()
    {
        close();
        m_popup_view = m_markup.instantiate_template( "language-popup", m_popup_doc, m_popup_doc.root() );
        m_popup = m_popup_view.find( "popup" );
        m_list = m_popup_view.find( "list" );
        m_none = m_popup_view.find( "none" );
        m_popup_localizer.apply( m_popup );

        m_search = std::make_unique<ui::text_field>( m_popup_doc, m_root.popup_interaction(), m_popup_view.find( "search" ),
                                                     launcher_field_options( m_board, m_placeholder ) );
        m_popup_doc.add_class( m_search->box(), "field" );
        m_root.popup_interaction().set_focus( m_search->box() );
        m_doc.set_state( m_add, ui::state_bit::checked, true );
        rebuild_rows();
    }

    void language_picker::close()
    {
        m_rows.clear();
        m_search.reset();   // document から外れる
        m_popup_view.destroy( m_popup_doc );
        m_popup = m_list = m_none = {};
        if( m_doc.alive( m_add ) )
        {
            m_doc.set_state( m_add, ui::state_bit::checked, false );
        }
    }

    void language_picker::popup_dismiss()
    {
        close();
        m_dismissed = true;
    }

    void language_picker::set_search_placeholder( std::string_view text )
    {
        m_placeholder = text;
        if( m_search )
        {
            m_search->set_placeholder( text );
        }
    }

    void language_picker::add( std::string_view tag )
    {
        const std::string copy( tag );
        if( std::ranges::find( m_languages, copy ) == m_languages.end() )
        {
            m_languages.push_back( copy );
            m_changed = true;
        }
        rebuild_chips();
        rebuild_rows();
    }

    void language_picker::remove( std::size_t index )
    {
        m_languages.erase( m_languages.begin() + static_cast<std::ptrdiff_t>( index ) );
        m_changed = true;
        rebuild_chips();
        rebuild_rows();
    }

    // 選んだ言語のチップ(「＋ 言語を追加」の前に並べる)
    void language_picker::rebuild_chips()
    {
        for( item& c : m_chip_views )
        {
            c.view.destroy( m_doc );
        }
        m_chip_views.clear();
        for( const std::string& tag : m_languages )
        {
            const ne::catalog_language* language = ne::find_catalog_language( tag );
            item& c = m_chip_views.emplace_back();
            c.tag = tag;
            c.view = m_markup.instantiate_template( "language-chip", m_doc, m_chips );
            c.root = c.view.find( "chip" );
            m_doc.move( c.root, m_chips, m_add );
            m_doc.set_language( c.root, tag );
            m_doc.set_text( c.view.find( "label" ), language ? language->native_name : std::string_view( tag ) );
        }
    }

    // まだ選んでいない言語のうち、探すフィールドに合うもの(表の順)。一覧が開いていなければ何もしない
    void language_picker::rebuild_rows()
    {
        for( item& r : m_rows )
        {
            r.view.destroy( m_popup_doc );
        }
        m_rows.clear();
        if( !is_open() )
        {
            return;
        }
        for( const ne::catalog_language& language : ne::catalog_languages() )
        {
            if( std::ranges::find( m_languages, language.tag ) != m_languages.end() || !ne::language_matches( language, m_search->text() ) )
            {
                continue;
            }
            item& r = m_rows.emplace_back();
            r.tag = std::string( language.tag );
            r.view = m_markup.instantiate_template( "language-row", m_popup_doc, m_list );
            r.root = r.view.find( "row" );
            m_popup_doc.set_language( r.view.find( "native" ), language.tag );   // 英語の名前は UI の言語のまま
            m_popup_doc.set_text( r.view.find( "native" ), language.native_name );
            m_popup_doc.set_text( r.view.find( "english" ), std::format( "{} · {}", language.english_name, language.tag ) );
        }
        m_popup_doc.toggle_class( m_none, "hidden", !m_rows.empty() );
    }

    // 一覧が開いている間のキーはポップアップのレイヤーに来る(ui_root)
    bool language_picker::escape_pressed() const noexcept
    {
        for( const ne::platform::text_event& e : m_root.input( m_root.popup_layer() ).text_events )
        {
            if( e.type == ne::platform::text_event::kind::key && e.pressed_key == ne::platform::key::escape )
            {
                return true;
            }
        }
        return false;
    }
}
