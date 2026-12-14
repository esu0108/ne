#include "render/features/bake_lighting.h"

#include "render/features/lighting_common.h"

namespace ne::render::features
{
    shader::bake_lighting make_bake_lighting( const render_view& view )
    {
        shader::bake_lighting lighting = {};
        lighting.light_direction = glm::normalize( view.light.direction );
        lighting.light_illuminance = view.light.illuminance;
        lighting.light_probes = shader::invalid_index;
        lighting.light_probe_index = shader::invalid_index;
        lighting.environment = make_environment_light( view );
        return lighting;
    }
}
