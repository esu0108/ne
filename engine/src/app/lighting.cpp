#include "ne/app/lighting.h"

#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"

namespace ne::app
{
    scene_lighting lighting_from( const entt::registry& registry )
    {
        scene_lighting out;
        lighting_from( registry, out );
        return out;
    }

    void lighting_from( const entt::registry& registry, scene_lighting& out )
    {
        out.light = {};
        out.directional_lights = 0;
        out.local_lights.clear();

        const auto suns = registry.view<scene::directional_light, scene::transform>();
        for( const entt::entity entity : suns )
        {
            if( out.directional_lights++ == 0 )
            {
                const scene::directional_light& sun = suns.get<scene::directional_light>( entity );
                const glm::mat4 world = scene::world_matrix( registry, entity );
                out.light.direction = glm::normalize( -glm::vec3( world[ 2 ] ) );
                out.light.illuminance = sun.color * sun.illuminance;
            }
        }
        const auto ambient = registry.view<scene::ambient_light>();
        if( !ambient.empty() )
        {
            const scene::ambient_light& a = registry.get<scene::ambient_light>( *ambient.begin() );
            out.light.sky_ambient = a.sky;
            out.light.ground_ambient = a.ground;
        }

        for( const auto [ entity, light ] : registry.view<scene::point_light>().each() )
        {
            if( registry.all_of<scene::transform>( entity ) )
            {
                out.local_lights.push_back( { .position = glm::vec3( scene::world_matrix( registry, entity )[ 3 ] ),
                                              .range = light.range,
                                              .intensity = light.color * light.intensity,
                                              .cast_shadows = light.cast_shadows,
                                              .shadow_key = entt::to_integral( entity ) } );
            }
        }
        for( const auto [ entity, light ] : registry.view<scene::spot_light>().each() )
        {
            if( registry.all_of<scene::transform>( entity ) )
            {
                const glm::mat4 world = scene::world_matrix( registry, entity );
                out.local_lights.push_back( { .position = glm::vec3( world[ 3 ] ),
                                              .range = light.range,
                                              .intensity = light.color * light.intensity,
                                              .direction = glm::normalize( -glm::vec3( world[ 2 ] ) ),
                                              .inner_angle = light.inner_angle,
                                              .outer_angle = light.outer_angle,
                                              .cast_shadows = light.cast_shadows,
                                              .shadow_key = entt::to_integral( entity ) } );
            }
        }
    }
}
