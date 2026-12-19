#include "render/features/lighting_common.h"

#include "ne/render/environment.h"
#include "ne/render/environment_light.h"

#include <cmath>

namespace ne::render::features
{
    shader::environment_light make_environment_light( const render_view& view, u32 brdf_lut ) { return environment_light_of( view, brdf_lut ); }
}

namespace ne::render
{
    shader::environment_light environment_light_of( const render_view& view, u32 brdf_lut )
    {
        shader::environment_light light = {};
        light.sky_ambient = view.light.sky_ambient;
        light.cube = shader::invalid_index;
        light.ground_ambient = view.light.ground_ambient;
        light.brdf_lut = brdf_lut;
        light.rotation = glm::vec2( 1.0f, 0.0f );
        light.intensity = 1.0f;
        light.max_mip = 0.0f;
        const environment_lighting* lighting = view.parameters.find<environment_lighting>();
        if( !lighting )
        {
            return light;
        }
        const environment_layer& layer = lighting->lighting;
        if( const gpu_environment* environment = layer.environment.get() )
        {
            light.cube = environment->cube_bindless;
            for( u32 i = 0; i < shader::sh9_count; ++i )
            {
                light.sh[ i ] = glm::vec4( environment->irradiance_sh[ i ], 0.0f );
            }
            light.rotation = glm::vec2( std::cos( layer.rotation ), std::sin( layer.rotation ) );
            light.intensity = layer.intensity;
            light.max_mip = static_cast<float>( environment->mip_count - 1 );
        }
        return light;
    }
}
