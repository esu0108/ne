#include "ne/ui/title_bar.h"

#include <cmath>

namespace ne::ui
{
    namespace
    {
        // 組み込みの見た目(Windows 11 の暗いタイトルバーに近い)
        constexpr std::string_view builtin_text = R"nss(
            .title-bar { background: #1c1c22; color: #e8e8ee; }
            .title-bar.inactive { color: #e8e8ee80; }
            .title-bar-text { font-size: 12px; white-space: nowrap; }
            .title-bar-button { transition: background 0.08s ease-out; }
            .title-bar-button:hover { background: #ffffff1a; }
            .title-bar-button:pressed { background: #ffffff0d; transition: none; }
            .title-bar-close:hover { background: #c42b1c; }
            .title-bar-close:pressed { background: #c42b1cc0; }
        )nss";

        const style_sheet& builtin_style()
        {
            static const builtin_style_sheet builtin_sheet( builtin_text, "<ui::title_bar>" );
            return builtin_sheet.sheet;
        }

        constexpr float button_width = 46.0f;   // Windows 11 の標準のボタンと同じ幅

        platform::pixel_rect to_pixels( const rect& r ) noexcept
        {
            return { static_cast<i32>( std::floor( r.min.x ) ), static_cast<i32>( std::floor( r.min.y ) ),
                     static_cast<i32>( std::ceil( r.max.x ) ), static_cast<i32>( std::ceil( r.max.y ) ) };
        }
    }

    title_bar::title_bar( text_system& text, const title_bar_options& options )
        : m_doc( text ), m_ui( m_doc, options.input )
    {
        m_doc.add_style_sheet( builtin_style(), style_layer::component );
        m_doc.add_style_sheet( m_sheet, style_layer::application );   // style() の規則(組み込みの規則の後に重なる)
        layout_style& root = m_doc.edit_layout( m_doc.root() );
        root.direction = flex_direction::column;
        root.align_items = align::stretch;
        m_doc.edit_visual( m_doc.root() ).hit_testable = false;   // 帯の外は選ばない(wants_pointer が false)

        layout_style bar_layout;
        bar_layout.height = length::px( options.height );
        bar_layout.flex_shrink = 0.0f;
        bar_layout.align_items = align::center;
        m_bar = m_doc.create( m_doc.root(), "title-bar", bar_layout );

        layout_style title_layout;
        title_layout.margin.left = 12.0f;
        title_layout.margin.right = 12.0f;
        title_layout.flex_shrink = 0.0f;
        m_title_text = options.title;
        m_title = m_doc.create_text( m_bar, m_title_text, {}, title_layout );
        m_doc.add_class( m_title, "title-bar-text" );

        layout_style content_layout;
        content_layout.flex_grow = 1.0f;
        content_layout.height = length::percent( 100.0f );
        content_layout.align_items = align::center;
        content_layout.overflow = overflow::hidden;
        m_content = m_doc.create( m_bar, "title-bar-content", content_layout );
        m_doc.edit_visual( m_content ).hit_testable = false;   // 空いた所はタイトルバー(子だけが UI)

        m_minimize = add_button( "title-bar-button title-bar-minimize", glyph::minimize );
        m_maximize = add_button( "title-bar-button title-bar-maximize", glyph::maximize );
        m_close = add_button( "title-bar-button title-bar-close", glyph::close );
    }

    node title_bar::add_button( std::string_view classes, glyph kind )
    {
        layout_style box;
        box.width = length::px( button_width );
        box.height = length::percent( 100.0f );
        box.flex_shrink = 0.0f;
        box.justify_content = justify::center;
        box.align_items = align::center;
        const node b = m_doc.create( m_bar, classes, box );
        layout_style icon;
        icon.width = length::px( 10.0f );
        icon.height = length::px( 10.0f );
        visual_style look;
        look.hit_testable = false;
        m_doc.create_canvas(
            b, [ this, kind ]( draw_list& list, const canvas_context& c ) { paint_glyph( list, c, kind ); }, icon, look );
        return b;
    }

    void title_bar::paint_glyph( draw_list& list, const canvas_context& c, glyph kind ) const
    {
        color stroke = m_doc.visual( m_bar ).text_color.value_or( color::white() );
        if( kind == glyph::close && m_ui.hovered( m_close ) )
        {
            stroke = color::white();
        }
        const line_style s{ .stroke = stroke.with_alpha( c.opacity ), .width = 1.0f * c.scale, .cap = line_cap::butt };
        // 線の中心をピクセルの中心に合わせる(1px の線がにじまないように)
        const auto snap = []( float v ) { return std::floor( v ) + 0.5f; };
        const rect r{ glm::vec2( snap( c.content.min.x ), snap( c.content.min.y ) ), glm::vec2( snap( c.content.max.x ), snap( c.content.max.y ) ) };
        switch( kind )
        {
        case glyph::minimize:
        {
            const float y = snap( ( c.content.min.y + c.content.max.y ) * 0.5f );
            list.add_line( glm::vec2( r.min.x, y ), glm::vec2( r.max.x, y ), s );
            break;
        }
        case glyph::maximize:
            if( m_state.maximized )
            {
                // 元に戻す: 後ろの四角(右上にずらした2辺)と、手前の四角
                const float d = std::round( 2.0f * c.scale );
                const rect front{ glm::vec2( r.min.x, r.min.y + d ), glm::vec2( r.max.x - d, r.max.y ) };
                const glm::vec2 back[] = { glm::vec2( r.min.x + d, front.min.y ), glm::vec2( r.min.x + d, r.min.y ), glm::vec2( r.max.x, r.min.y ),
                                           glm::vec2( r.max.x, front.max.y - d ), glm::vec2( front.max.x, front.max.y - d ) };
                list.add_polyline( back, s );
                const glm::vec2 box[] = { front.min, glm::vec2( front.max.x, front.min.y ), front.max, glm::vec2( front.min.x, front.max.y ), front.min };
                list.add_polyline( box, s );
            }
            else
            {
                const glm::vec2 box[] = { r.min, glm::vec2( r.max.x, r.min.y ), r.max, glm::vec2( r.min.x, r.max.y ), r.min };
                list.add_polyline( box, s );
            }
            break;
        case glyph::close:
            list.add_line( c.content.min, c.content.max, s );
            list.add_line( glm::vec2( c.content.max.x, c.content.min.y ), glm::vec2( c.content.min.x, c.content.max.y ), s );
            break;
        }
    }

    void title_bar::set_title( std::string_view title )
    {
        if( title != m_title_text )
        {
            m_title_text = title;
            m_doc.set_text( m_title, m_title_text );
        }
    }

    void title_bar::begin_frame( const platform::input_state& pointer, float delta_time )
    {
        m_delta_time = delta_time;
        m_ui.process( pointer, {}, delta_time );
        m_action = m_ui.clicked( m_close )      ? title_bar_action::close
                   : m_ui.clicked( m_maximize ) ? title_bar_action::toggle_maximize
                   : m_ui.clicked( m_minimize ) ? title_bar_action::minimize
                                                : title_bar_action::none;
    }

    void title_bar::end_frame( glm::vec2 viewport, float scale, const title_bar_state& state )
    {
        m_state = state;
        m_doc.toggle_class( m_bar, "inactive", !state.active );
        m_doc.toggle_class( m_bar, "maximized", state.maximized );
        m_doc.update( viewport, scale, m_delta_time );

        platform::title_bar_layout& l = m_layout;
        l.height = static_cast<i32>( std::ceil( m_doc.bounds( m_bar ).max.y ) );
        l.minimize = to_pixels( m_doc.bounds( m_minimize ) );
        l.maximize = to_pixels( m_doc.bounds( m_maximize ) );
        l.close = to_pixels( m_doc.bounds( m_close ) );
        l.interactive.clear();
        for( node c = m_doc.first_child( m_content ); c.valid(); c = m_doc.next_sibling( c ) )
        {
            if( const rect r = m_doc.bounds( c ); !r.empty() )
            {
                l.interactive.push_back( to_pixels( r ) );
            }
        }
    }
}
