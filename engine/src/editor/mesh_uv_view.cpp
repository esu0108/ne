#include "mesh_uv_view.h"

#include "editor_theme.h"
#include "mesh_edges.h"
#include "panel_helpers.h"

#include <algorithm>
#include <cmath>

namespace ne::editor
{
    namespace
    {
        constexpr std::string_view style = R"nss(
.mesh-uv { draggable: true; background: $field; cursor: move; }
)nss";

        constexpr float fit_margin = 0.9f;      // 全体で [0, 1] が描く所の 90%
        constexpr float zoom_per_notch = 1.15f;
        constexpr float min_zoom = 0.05f;
        constexpr float max_zoom = 200.0f;
        constexpr int checker_cells = 8;
        constexpr ui::color checker_light = ui::color::rgb( 0x3A3E47 );
        constexpr ui::color checker_dark = ui::color::rgb( 0x2C2F36 );
        constexpr ui::color frame_color = theme::text_muted;
        constexpr ui::color edge_color = ui::color::rgba( 0xC9CDD6B0 );
        constexpr ui::color dim_edge_color = ui::color::rgba( 0x8D93A14C );
        constexpr ui::color selected_edge_color = theme::accent;
    }

    mesh_uv_view::mesh_uv_view( ui::document& doc, ui::interaction& input, ui::node parent ) : m_doc( doc ), m_input( input )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_mesh_uv_view.nss", style );
        m_canvas = m_doc.create_canvas( parent, [ this ]( ui::draw_list& list, const ui::canvas_context& context ) { paint( list, context ); },
                                        grow_layout() );
        m_doc.add_class( m_canvas, "mesh-uv" );
    }

    mesh_uv_view::~mesh_uv_view() = default;

    void mesh_uv_view::set_geometry( std::span<const glm::vec2> uvs, std::span<const std::span<const u32>> submeshes )
    {
        m_edges.clear();
        m_truncated = false;
        for( u32 s = 0; s < submeshes.size(); ++s )
        {
            for( const mesh_edge& e : unique_edges( submeshes[ s ] ) )   // 辺はサブメッシュごと(選んだものを強く描く)
            {
                if( m_edges.size() >= max_edges )
                {
                    m_truncated = true;
                    return;
                }
                if( e.b < uvs.size() )
                {
                    m_edges.push_back( { uvs[ e.a ], uvs[ e.b ], s } );
                }
            }
        }
    }

    void mesh_uv_view::set_background( uv_background background, u32 texture, ui::color flat ) noexcept
    {
        m_background = background;
        m_texture = texture;
        m_flat = flat;
    }

    void mesh_uv_view::fit() noexcept
    {
        m_center = glm::vec2( 0.5f );
        m_zoom = 1.0f;
    }

    float mesh_uv_view::pixels_per_unit( const ui::rect& area ) const noexcept
    {
        return std::max( std::min( area.width(), area.height() ), 1.0f ) * fit_margin * m_zoom;
    }

    glm::vec2 mesh_uv_view::to_screen( glm::vec2 uv, const ui::rect& area ) const noexcept
    {
        return ( area.min + area.max ) * 0.5f + ( uv - m_center ) * pixels_per_unit( area );
    }

    glm::vec2 mesh_uv_view::to_uv( glm::vec2 screen, const ui::rect& area ) const noexcept
    {
        return m_center + ( screen - ( area.min + area.max ) * 0.5f ) / pixels_per_unit( area );
    }

    void mesh_uv_view::process( const platform::input_state& raw )
    {
        const ui::rect area = m_doc.content_bounds( m_canvas );
        for( const ui::event& e : m_input.events() )
        {
            if( e.target != m_canvas )
            {
                continue;
            }
            switch( e.type )
            {
            case ui::event_type::double_click:
                fit();
                break;
            case ui::event_type::drag_start:
                m_dragging = true;
                break;
            case ui::event_type::drag:
                if( m_dragging )
                {
                    m_center -= e.delta / pixels_per_unit( area );
                }
                break;
            case ui::event_type::drag_end:
                m_dragging = false;
                break;
            default:
                break;
            }
        }
        if( raw.wheel != 0.0f && m_doc.bounds( m_canvas ).contains( raw.cursor ) )
        {
            // カーソルの下の UV を動かさない
            const glm::vec2 anchor = to_uv( raw.cursor, area );
            m_zoom = std::clamp( m_zoom * std::pow( zoom_per_notch, raw.wheel ), min_zoom, max_zoom );
            m_center += anchor - to_uv( raw.cursor, area );
        }
    }

    void mesh_uv_view::paint( ui::draw_list& list, const ui::canvas_context& context ) const
    {
        const ui::rect& area = context.content;
        if( area.empty() )
        {
            return;
        }
        list.push_clip( area );
        const glm::vec2 low = to_screen( glm::vec2( 0.0f ), area );
        const glm::vec2 high = to_screen( glm::vec2( 1.0f ), area );
        if( m_background == uv_background::base_color )
        {
            if( m_texture != 0 )
            {
                list.add_image( { low, high }, m_texture, { .tint = m_flat.with_alpha( context.opacity ) } );
            }
            else
            {
                list.add_box( { low, high }, { .fill = m_flat.with_alpha( context.opacity ) } );
            }
        }
        else
        {
            const glm::vec2 cell = ( high - low ) / static_cast<float>( checker_cells );
            for( int y = 0; y < checker_cells; ++y )
            {
                for( int x = 0; x < checker_cells; ++x )
                {
                    const glm::vec2 at = low + cell * glm::vec2( static_cast<float>( x ), static_cast<float>( y ) );
                    list.add_box( { at, at + cell }, { .fill = ( ( x + y ) % 2 == 0 ? checker_light : checker_dark ).with_alpha( context.opacity ) } );
                }
            }
        }
        const ui::line_style frame{ .stroke = frame_color.with_alpha( context.opacity ), .width = context.scale };
        list.add_line( low, { high.x, low.y }, frame );
        list.add_line( { high.x, low.y }, high, frame );
        list.add_line( high, { low.x, high.y }, frame );
        list.add_line( { low.x, high.y }, low, frame );

        const float width = context.scale;
        const auto draw_edges = [ & ]( bool selected_pass ) {
            for( const edge& e : m_edges )
            {
                const bool selected = m_selected >= 0 && e.submesh == static_cast<u32>( m_selected );
                if( selected != selected_pass )
                {
                    continue;
                }
                const ui::color c = m_selected < 0 ? edge_color : selected ? selected_edge_color : dim_edge_color;
                list.add_line( to_screen( e.a, area ), to_screen( e.b, area ), { .stroke = c.with_alpha( context.opacity ), .width = width } );
            }
        };
        draw_edges( false );
        draw_edges( true );   // 選んだものを上に
        list.pop_clip();
    }
}
