#include "view_focus.h"

#include "ne/render/gpu_mesh.h"
#include "ne/scene/hierarchy.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace ne::editor
{
    std::optional<world_box> mesh_bounds( const entt::registry& registry, entt::entity e )
    {
        const scene::mesh_renderer* renderer = registry.try_get<scene::mesh_renderer>( e );
        const render::gpu_mesh* mesh = renderer != nullptr ? renderer->mesh.get() : nullptr;
        if( mesh == nullptr || !registry.all_of<scene::transform>( e ) )
        {
            return std::nullopt;
        }
        // 境界の箱の 8 つの角をワールドへ
        const glm::mat4 world = scene::world_matrix( registry, e );
        const glm::vec3 lo( mesh->bounds.aabb_min[ 0 ], mesh->bounds.aabb_min[ 1 ], mesh->bounds.aabb_min[ 2 ] );
        const glm::vec3 hi( mesh->bounds.aabb_max[ 0 ], mesh->bounds.aabb_max[ 1 ], mesh->bounds.aabb_max[ 2 ] );
        world_box box{ glm::vec3( std::numeric_limits<float>::max() ), glm::vec3( std::numeric_limits<float>::lowest() ) };
        for( int corner = 0; corner < 8; ++corner )
        {
            const glm::vec3 local( ( corner & 1 ) ? hi.x : lo.x, ( corner & 2 ) ? hi.y : lo.y, ( corner & 4 ) ? hi.z : lo.z );
            const glm::vec3 p( world * glm::vec4( local, 1.0f ) );
            box.min = glm::min( box.min, p );
            box.max = glm::max( box.max, p );
        }
        return box;
    }

    std::optional<world_box> selection_bounds( const entt::registry& registry, std::span<const entt::entity> selected )
    {
        std::optional<world_box> box;
        const auto add = [ & ]( const glm::vec3& lo, const glm::vec3& hi ) {
            if( !box )
            {
                box = world_box{ lo, hi };
                return;
            }
            box->min = glm::min( box->min, lo );
            box->max = glm::max( box->max, hi );
        };
        std::vector<entt::entity> pending( selected.begin(), selected.end() );
        while( !pending.empty() )
        {
            const entt::entity e = pending.back();
            pending.pop_back();
            if( !registry.valid( e ) )
            {
                continue;
            }
            scene::for_each_child( registry, e, [ & ]( entt::entity child ) { pending.push_back( child ); } );
            if( !registry.all_of<scene::transform>( e ) )
            {
                continue;
            }
            if( const std::optional<world_box> mesh = mesh_bounds( registry, e ) )
            {
                add( mesh->min, mesh->max );
                continue;
            }
            const glm::vec3 p( scene::world_matrix( registry, e )[ 3 ] );
            add( p - glm::vec3( point_radius ), p + glm::vec3( point_radius ) );
        }
        return box;
    }

    glm::vec3 focus_position( const glm::quat& rotation, float vertical_fov, float aspect, const world_box& box, float margin ) noexcept
    {
        const float radius = std::max( box.radius(), 0.05f ) * margin;
        const float half_vertical = std::max( vertical_fov * 0.5f, 0.01f );
        const float half_horizontal = std::atan( std::tan( half_vertical ) * std::max( aspect, 0.01f ) );
        const float distance = radius / std::sin( std::min( half_vertical, half_horizontal ) );
        const glm::vec3 forward = rotation * glm::vec3( 0.0f, 0.0f, -1.0f );
        return box.center() - forward * distance;
    }

    void view_focus::start( const glm::vec3& from, const glm::vec3& to, float duration ) noexcept
    {
        m_from = from;
        m_to = to;
        m_duration = std::max( duration, 1e-3f );
        m_time = 0.0f;
        m_active = true;
    }

    std::optional<glm::vec3> view_focus::update( float delta_time ) noexcept
    {
        if( !m_active )
        {
            return std::nullopt;
        }
        m_time += delta_time;
        const float t = std::clamp( m_time / m_duration, 0.0f, 1.0f );
        if( t >= 1.0f )
        {
            m_active = false;
            return m_to;
        }
        const float eased = 1.0f - ( 1.0f - t ) * ( 1.0f - t ) * ( 1.0f - t );   // 終わりで減速
        return glm::mix( m_from, m_to, eased );
    }
}
