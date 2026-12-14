#include "support/editor_host_fixture.h"

#include "ne/editor/editor_texts.h"

#include <string>

namespace ne::test
{
    namespace
    {
        ui::node make_view( ui::document& doc, glm::vec2 size )
        {
            ui::layout_style column;
            column.direction = ui::flex_direction::column;
            column.width = ui::length::px( size.x );
            column.height = ui::length::px( size.y );
            return doc.create( doc.root(), column );
        }
    }

    editor_host_fixture::editor_host_fixture( const editor_host_options& options )
        : ui_fixture( options.viewport, options.interaction ),
          view( make_view( doc, options.view_size.value_or( options.viewport ) ) ),
          host{ .doc = doc, .input = input, .root = root, .texts = texts, .clipboard = options.clipboard ? &clipboard : nullptr, .view = view }
    {
        editor::add_editor_texts( texts );
    }

    void editor_host_fixture::frame( const platform::input_state& raw, float delta_time )
    {
        ui_frame( raw, delta_time, [ & ]( const platform::input_state& layer_input ) {
            process_tab( { .raw = raw,
                           .input = layer_input,
                           .delta_time = delta_time,
                           .selected = selected,
                           .drag = { .asset = dragging },
                           .gamepads = gamepads,
                           .game_input = game_input,
                           .game_gamepads = game_gamepads } );
        } );
    }

    void editor_host_fixture::process_tab( const editor::editor_frame& f )
    {
        editor::editor_document* tab = current_tab();
        if( !tab )
        {
            return;
        }
        tab->process( f );
        tab->update( f.delta_time );
        tab->history().update( tab->interacting() );
    }

    void editor_host_fixture::type( ui::text_field& field, std::string_view typed, bool enter )
    {
        frame( click_at( center( field.box() ) ) );
        field.select_all();
        frame( with_text( at( glm::vec2( -10.0f ) ), std::string( typed ) ) );
        if( enter )
        {
            frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::enter ) );
        }
    }
}
