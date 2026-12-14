#include "ne/physics/debug_draw.h"

#include "ne/physics/components.h"
#include "ne/scene/hierarchy.h"

#include <entt/entity/registry.hpp>

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <variant>

namespace ne::physics
{
    namespace
    {
        glm::mat4 pose_matrix( const scene::transform& t ) noexcept
        {
            glm::mat4 m = glm::mat4_cast( t.rotation );
            m[ 3 ] = glm::vec4( t.position, 1.0f );
            return m;
        }

        float max_component( const glm::vec3& v ) noexcept { return std::max( { std::abs( v.x ), std::abs( v.y ), std::abs( v.z ) } ); }
    }

    void draw_colliders( const entt::registry& registry, scene::debug_draw& debug, const collider_colors& colors, bool depth_test )
    {
        for( const entt::entity e : registry.view<collider, scene::transform>() )
        {
            const scene::transform pose = scene::world_pose( registry, e );
            const rigid_body* body = registry.try_get<rigid_body>( e );
            const glm::vec4 color = registry.get<collider>( e ).sensor          ? colors.sensor
                                    : body == nullptr                         ? colors.static_body
                                    : body->motion == motion_type::kinematic ? colors.kinematic
                                                                             : colors.dynamic;
            const scene::debug_style style{ .color = color, .depth_test = depth_test };
            const glm::mat4 world = pose_matrix( pose );
            const float uniform = max_component( pose.scale );
            std::visit(
                [ & ]( const auto& s ) {
                    using shape_type = std::decay_t<decltype( s )>;
                    if constexpr( std::is_same_v<shape_type, box_shape> )
                    {
                        debug.box( world, s.half_extents * glm::abs( pose.scale ), style );
                    }
                    else if constexpr( std::is_same_v<shape_type, sphere_shape> )
                    {
                        debug.sphere( pose.position, s.radius * uniform, style );
                    }
                    else if constexpr( std::is_same_v<shape_type, capsule_shape> )
                    {
                        const capsule_shape scaled = scaled_capsule( s, pose.scale );
                        debug.capsule( world, scaled.half_height, scaled.radius, style );
                    }
                    else
                    {
                        debug.axes( world, 0.25f, style );   // メッシュの形は位置と向きだけ
                    }
                },
                registry.get<collider>( e ).shape );
        }
        for( const entt::entity e : registry.view<character_controller, scene::transform>() )
        {
            const character_controller& c = registry.get<character_controller>( e );
            const glm::vec3 feet = scene::world_pose( registry, e ).position;   // 足元。カプセルは立っている(向きは使わない)
            glm::mat4 world( 1.0f );
            world[ 3 ] = glm::vec4( feet + glm::vec3( 0.0f, c.height * 0.5f, 0.0f ), 1.0f );
            debug.capsule( world, std::max( c.height * 0.5f - c.radius, 0.0f ), c.radius, { .color = colors.character, .depth_test = depth_test } );
        }
    }
}
