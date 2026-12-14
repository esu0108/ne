#include "ui_resize_session.h"

#include "nss_source.h"
#include "nui_source.h"

#include <format>
#include <utility>

namespace ne::editor
{
    ui_resize_session::ui_resize_session( const resize_start& origin, u32 element_index, texts before, std::vector<resize_target> targets )
        : m_start( origin ), m_element( element_index ), m_original( std::move( before ) ), m_targets( std::move( targets ) ),
          m_started( origin.edge != resize_edge::move )
    {
    }

    bool ui_resize_session::started( glm::vec2 pointer, float threshold )
    {
        m_started = m_started || glm::length( pointer - m_start.pointer ) > threshold;
        return m_started;
    }

    ui_resize_session::texts ui_resize_session::at( glm::vec2 pointer, bool snap ) const
    {
        texts out = m_original;
        const std::vector<resize_value> values = ui_resize_handles::values( m_start, pointer, snap );
        for( std::size_t i = 0; i < values.size() && i < m_targets.size(); ++i )
        {
            const std::string value = std::format( "{}px", values[ i ].value );
            if( const std::optional<u32> sheet = m_targets[ i ].sheet; sheet && *sheet < out.sheets.size() )
            {
                std::string& text = out.sheets[ *sheet ];
                const nss_source source = nss_source::parse( text );
                text = nss_set_property( text, source.rules[ m_targets[ i ].rule ], values[ i ].property, value );
            }
            else
            {
                const nui_source source = nui_source::parse( out.markup );
                const nui_element& e = source.elements[ m_element ];
                const nui_attribute* style = e.attribute( "style" );
                out.markup = nui_set_attribute( out.markup, e, "style", nss_style_set_property( style ? style->value : std::string(), values[ i ].property, value ) );
            }
        }
        return out;
    }
}
