#include "ne/nav/components.h"

#include "ne/scene/component_registry.h"
#include "ne/scene/components.h"

#include <entt/entity/registry.hpp>

#include <algorithm>
#include <cmath>

namespace ne::nav
{
    void register_components( scene::component_registry& components )
    {
        reflect::type_registry& types = components.types();
        types.structure<agent_type>( "nav_agent_type" )
            .field<&agent_type::name>( "name" )
            .field<&agent_type::radius>( "radius" )
            .field<&agent_type::height>( "height" )
            .field<&agent_type::max_climb>( "max_climb" )
            .field<&agent_type::max_slope>( "max_slope" );
        types.structure<build_settings>( "nav_build_settings" )
            .field<&build_settings::cell_size>( "cell_size" )
            .field<&build_settings::cell_height>( "cell_height" )
            .field<&build_settings::tile_size>( "tile_size" )
            .field<&build_settings::max_edge_length>( "max_edge_length" )
            .field<&build_settings::max_simplification>( "max_simplification" )
            .field<&build_settings::min_region_cells>( "min_region_cells" )
            .field<&build_settings::merge_region_cells>( "merge_region_cells" )
            .field<&build_settings::detail_sample_distance>( "detail_sample_distance" )
            .field<&build_settings::detail_max_error>( "detail_max_error" )
            .field<&build_settings::dynamic_obstacles>( "dynamic_obstacles" )
            .field<&build_settings::max_obstacles>( "max_obstacles" );
        types.enumeration<link_kind>( "nav_link_kind", { { "walk", link_kind::walk }, { "jump", link_kind::jump }, { "climb", link_kind::climb } } );
        types.structure<obstacle_box_shape>( "nav_obstacle_box" ).field<&obstacle_box_shape::half_extents>( "half_extents" );
        types.structure<obstacle_cylinder_shape>( "nav_obstacle_cylinder" )
            .field<&obstacle_cylinder_shape::radius>( "radius" )
            .field<&obstacle_cylinder_shape::height>( "height" );
        components.component<nav_mesh_settings>( "nav_mesh_settings" )
            .field<&nav_mesh_settings::agent>( "agent" )
            .field<&nav_mesh_settings::build>( "build" )
            .field<&nav_mesh_settings::baked>( "baked" );
        components.component<nav_modifier>( "nav_modifier" )
            .field<&nav_modifier::half_extents>( "half_extents" )
            .field<&nav_modifier::area>( "area" );
        components.component<nav_link>( "nav_link" )
            .field<&nav_link::end>( "end" )
            .field<&nav_link::end_offset>( "end_offset" )
            .field<&nav_link::radius>( "radius" )
            .field<&nav_link::bidirectional>( "bidirectional" )
            .field<&nav_link::area>( "area" )
            .field<&nav_link::kind>( "kind" );
        components.component<nav_agent>( "nav_agent" )
            .field<&nav_agent::speed>( "speed" )
            .field<&nav_agent::acceleration>( "acceleration" )
            .field<&nav_agent::stopping_distance>( "stopping_distance" )
            .field<&nav_agent::priority>( "priority" )
            .field<&nav_agent::face_movement>( "face_movement" );
        components.component<nav_obstacle>( "nav_obstacle" )
            .field<&nav_obstacle::shape>( "shape" )
            .field<&nav_obstacle::carve>( "carve" )
            .field<&nav_obstacle::carve_delay>( "carve_delay" );
    }

    obstacle_shape world_obstacle_shape( const nav_obstacle& obstacle, const scene::transform& pose )
    {
        const glm::vec3 scale = glm::abs( pose.scale );
        if( const auto* cylinder = std::get_if<obstacle_cylinder_shape>( &obstacle.shape ) )
        {
            return cylinder_obstacle{ .bottom = pose.position, .radius = cylinder->radius * std::max( scale.x, scale.z ), .height = cylinder->height * scale.y };
        }
        const glm::vec3 forward = pose.rotation * glm::vec3( 0.0f, 0.0f, 1.0f );
        return box_obstacle{ .center = pose.position,
                             .half_extents = std::get<obstacle_box_shape>( obstacle.shape ).half_extents * scale,
                             .yaw = std::atan2( forward.x, forward.z ) };
    }

    const nav_mesh* baked_nav_mesh( const entt::registry& registry )
    {
        for( const auto [ entity, settings ] : registry.view<const nav_mesh_settings>().each() )
        {
            if( const nav_mesh* mesh = settings.baked.get(); mesh != nullptr )
            {
                return mesh;
            }
        }
        return nullptr;
    }
}
