#include "ne/nav/debug_draw.h"

#include "ne/nav/components.h"
#include "ne/nav/crowd.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"

#include <entt/entity/registry.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>

namespace ne::nav
{
    glm::vec4 area_color( area_id area ) noexcept
    {
        if( area == ground )
        {
            return { 0.2f, 0.75f, 1.0f, 1.0f };
        }
        constexpr std::array<glm::vec4, 6> palette = { glm::vec4( 0.3f, 1.0f, 0.4f, 1.0f ), glm::vec4( 1.0f, 0.8f, 0.2f, 1.0f ), glm::vec4( 1.0f, 0.4f, 0.8f, 1.0f ),
                                                       glm::vec4( 0.6f, 0.5f, 1.0f, 1.0f ), glm::vec4( 1.0f, 0.5f, 0.3f, 1.0f ), glm::vec4( 0.8f, 1.0f, 0.6f, 1.0f ) };
        return palette[ area % palette.size() ];
    }

    void draw_nav_mesh( const nav_mesh& mesh, scene::debug_draw& debug, const nav_draw_options& options )
    {
        const glm::vec3 up( 0.0f, options.lift, 0.0f );
        mesh.for_each_polygon( [ & ]( std::span<const glm::vec3> points, area_id area ) {
            const scene::debug_style style{ .color = area_color( area ), .depth_test = options.depth_test, .width = options.width };
            for( std::size_t i = 0; i < points.size(); ++i )
            {
                debug.line( points[ i ] + up, points[ ( i + 1 ) % points.size() ] + up, style );
            }
        } );
    }

    void draw_nav_path( const nav_path& path, scene::debug_draw& debug, const glm::vec4& color, float lift )
    {
        const glm::vec3 up( 0.0f, lift, 0.0f );
        const scene::debug_style style{ .color = color, .depth_test = false, .width = 3.0f };
        for( std::size_t i = 1; i < path.points.size(); ++i )
        {
            debug.line( path.points[ i - 1 ] + up, path.points[ i ] + up, style );
        }
        for( const glm::vec3& p : path.points )
        {
            debug.circle( p + up, glm::vec3( 0.0f, 1.0f, 0.0f ), 0.15f, style );
        }
    }

    void draw_nav_agents( const entt::registry& registry, float radius, scene::debug_draw& debug )
    {
        const glm::vec3 up( 0.0f, 0.1f, 0.0f );
        for( const auto [ e, agent, t ] : registry.view<const nav_agent, const scene::transform>().each() )
        {
            const nav_agent_state* state = registry.try_get<nav_agent_state>( e );
            const agent_status status = state != nullptr ? state->status : agent_status::idle;
            const glm::vec4 color = status == agent_status::moving        ? glm::vec4( 0.3f, 1.0f, 0.4f, 1.0f )
                                    : status == agent_status::arrived     ? glm::vec4( 0.2f, 0.75f, 1.0f, 1.0f )
                                    : status == agent_status::unreachable ? glm::vec4( 1.0f, 0.5f, 0.2f, 1.0f )
                                                                          : glm::vec4( 0.6f, 0.6f, 0.6f, 1.0f );
            const scene::debug_style style{ .color = color, .depth_test = false, .width = 2.0f };
            debug.circle( t.position + up, glm::vec3( 0.0f, 1.0f, 0.0f ), radius, style );
            if( state == nullptr )
            {
                continue;
            }
            glm::vec3 from = t.position;
            for( const path_corner& c : state->path )
            {
                const glm::vec3& corner = c.position;
                debug.line( from + up, corner + up, { .color = glm::vec4( color.r, color.g, color.b, 0.5f ), .depth_test = false, .width = 1.0f } );
                from = corner;
            }
            if( glm::dot( state->velocity, state->velocity ) > 1e-4f )
            {
                debug.arrow( t.position + up, t.position + up + state->velocity * 0.5f, style );
            }
        }
    }

    void draw_nav_obstacles( const entt::registry& registry, scene::debug_draw& debug )
    {
        const scene::debug_style style{ .color = glm::vec4( 1.0f, 0.55f, 0.15f, 1.0f ), .depth_test = false, .width = 2.0f };
        for( const auto [ e, o, local ] : registry.view<const nav_obstacle, const scene::transform>().each() )
        {
            const obstacle_shape shape = world_obstacle_shape( o, scene::world_pose( registry, e ) );
            if( const auto* box = std::get_if<box_obstacle>( &shape ) )
            {
                const glm::quat yaw = glm::angleAxis( box->yaw, glm::vec3( 0.0f, 1.0f, 0.0f ) );
                debug.box( scene::transform{ .position = box->center, .rotation = yaw }.matrix(), box->half_extents, style );
                continue;
            }
            const auto& cylinder = std::get<cylinder_obstacle>( shape );
            const glm::vec3 top = cylinder.bottom + glm::vec3( 0.0f, cylinder.height, 0.0f );
            const float r = cylinder.radius;
            debug.circle( cylinder.bottom, glm::vec3( 0.0f, 1.0f, 0.0f ), r, style );
            debug.circle( top, glm::vec3( 0.0f, 1.0f, 0.0f ), r, style );
            for( const glm::vec3 side : { glm::vec3( r, 0.0f, 0.0f ), glm::vec3( -r, 0.0f, 0.0f ), glm::vec3( 0.0f, 0.0f, r ), glm::vec3( 0.0f, 0.0f, -r ) } )
            {
                debug.line( cylinder.bottom + side, top + side, style );
            }
        }
    }

    void draw_nav_links( std::span<const off_mesh_link> links, scene::debug_draw& debug, const glm::vec4& color )
    {
        const scene::debug_style style{ .color = color, .depth_test = false, .width = 2.0f };
        const glm::vec3 up( 0.0f, 1.0f, 0.0f );
        for( const off_mesh_link& l : links )
        {
            constexpr int segments = 12;
            const auto at = [ & ]( float t ) { return link_point( l.start, l.end, l.kind, t ); };
            for( int i = 0; i < segments - 1; ++i )
            {
                debug.line( at( static_cast<float>( i ) / segments ), at( static_cast<float>( i + 1 ) / segments ), style );
            }
            debug.arrow( at( static_cast<float>( segments - 1 ) / segments ), l.end, style );
            if( l.bidirectional )
            {
                debug.arrow( at( 1.0f / segments ), l.start, style );
            }
            debug.circle( l.start + up * 0.05f, up, l.radius, style );
            debug.circle( l.end + up * 0.05f, up, l.radius, style );
        }
    }
}
