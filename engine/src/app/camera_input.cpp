#include "ne/app/camera_input.h"

namespace ne::app
{
    scene::fly_camera_input fly_camera_input_from( const platform::input_state& input ) noexcept
    {
        using platform::key;
        const auto axis = [ & ]( key positive, key negative ) {
            return ( input.down( positive ) ? 1.0f : 0.0f ) - ( input.down( negative ) ? 1.0f : 0.0f );
        };
        scene::fly_camera_input out;
        if( input.down( platform::mouse_button::right ) )
        {
            out.look = input.mouse_delta;
        }
        out.move = glm::vec3( axis( key::d, key::a ), axis( key::e, key::q ), axis( key::s, key::w ) );
        out.speed_steps = input.wheel;
        out.fast = input.down( key::shift );
        return out;
    }

    scene::third_person_camera_input third_person_camera_input_from( const platform::input_actions& actions ) noexcept
    {
        return { .look = actions.axis2( "camera_look" ), .turn = actions.axis2( "camera_turn" ), .zoom = actions.axis( "camera_zoom" ) };
    }

    scene::strategy_camera_input strategy_camera_input_from( const platform::input_actions& actions, float viewport_height ) noexcept
    {
        scene::strategy_camera_input input;
        input.pan = actions.axis2( "camera_pan" );
        input.rotate = actions.axis( "camera_rotate" ) + actions.axis2( "camera_turn" ).x;
        input.zoom = actions.axis( "camera_zoom" );
        input.viewport_height = viewport_height;
        const glm::vec2 mouse = actions.axis2( "camera_look" );
        if( actions.down( "camera_drag" ) )
        {
            input.drag = mouse;
        }
        else if( actions.down( "camera_orbit" ) )
        {
            input.look = mouse;
        }
        return input;
    }
}
