#include "strings_cell_editor.h"

#include "editor_theme.h"
#include "panel_helpers.h"

#include <utility>

namespace ne::editor
{
    strings_cell_editor::strings_cell_editor( ui::document& doc, ui::interaction& input, ui::clipboard* clipboard )
        : m_doc( doc ), m_input( input ), m_clipboard( clipboard )
    {
    }

    strings_cell_editor::~strings_cell_editor() { m_field.reset(); }

    void strings_cell_editor::open( ui::node place, const strings_cell& at, std::string text )
    {
        (void)close( false );
        m_field = std::make_unique<ui::text_field>( m_doc, m_input, place, editor_field_options( 12.0f, m_clipboard ), grow_layout() );
        m_doc.add_class( m_field->box(), "lz-editor" );
        m_field->set_text( text );
        m_input.set_focus( m_field->box() );
        m_at = at;
        m_original = std::move( text );
        m_commit.reset( true );
    }

    std::optional<strings_cell_editor::finished> strings_cell_editor::process( const editor_frame& frame )
    {
        if( !m_field )
        {
            return std::nullopt;
        }
        m_field->process();
        std::optional<strings_move> then;
        bool cancel = false;
        for( const platform::text_event& t : frame.input.text_events )
        {
            if( t.type != platform::text_event::kind::key || t.control || t.alt )
            {
                continue;
            }
            if( t.pressed_key == platform::key::tab )
            {
                then = t.shift ? strings_move::previous : strings_move::next;
            }
            cancel = cancel || t.pressed_key == platform::key::escape;
        }
        const bool left = m_commit.left( *m_field );
        if( cancel )
        {
            return end( false, std::nullopt, false );
        }
        if( m_field->submitted() )
        {
            return end( true, m_at.language ? std::optional<strings_move>( strings_move::down ) : then, false );
        }
        if( then )
        {
            return end( true, then, false );
        }
        if( left )
        {
            return end( true, std::nullopt, true );
        }
        return std::nullopt;
    }

    std::optional<strings_cell_editor::finished> strings_cell_editor::close( bool commit )
    {
        return m_field ? std::optional<finished>( end( commit, std::nullopt, false ) ) : std::nullopt;
    }

    strings_cell_editor::finished strings_cell_editor::end( bool commit, std::optional<strings_move> then, bool outside )
    {
        const std::string typed = m_field->text();
        if( m_input.focused( m_field->box() ) )
        {
            m_input.set_focus( {} );
        }
        m_field.reset();
        finished out{ .at = std::exchange( m_at, strings_cell{} ), .typed = std::nullopt, .then = then, .outside = outside };
        if( commit && typed != m_original )
        {
            out.typed = typed;
        }
        return out;
    }
}
