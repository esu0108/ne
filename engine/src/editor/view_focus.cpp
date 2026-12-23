#include "view_focus.h"

#include "ne/render/gpu_mesh.h"
#include "ne/scene/hierarchy.h"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ne::editor
{
    std::optional<math::box> mesh_bounds( const entt::registry& registry, entt::entity e )
    {
        const scene::mesh_renderer* renderer = registry.try_get<scene::mesh_renderer>( e );
        const render::gpu_mesh* mesh = renderer != nullptr ? renderer->mesh.get() : nullptr;
        if( mesh == nullptr || !registry.all_of<scene::transform>( e ) )
        {
            return std::nullopt;
        }
        const math::box local{ glm::make_vec3( mesh->bounds.aabb_min ), glm::make_vec3( mesh->bounds.aabb_max ) };
        return math::transform_box( scene::world_matrix( registry, e ), local );
    }

    std::optional<math::box> selection_bounds( const entt::registry& registry, std::span<const entt::entity> selected )
    {
        std::optional<math::box> box;
        const auto add = [ & ]( const math::box& more ) { box = box ? box->merged( more ) : more; };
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
            if( const std::optional<math::box> mesh = mesh_bounds( registry, e ) )
            {
                add( *mesh );
                continue;
            }
            const glm::vec3 p( scene::world_matrix( registry, e )[ 3 ] );
            add( { p - glm::vec3( point_radius ), p + glm::vec3( point_radius ) } );
        }
        return box;
    }

    glm::vec3 focus_position( const glm::quat& rotation, float vertical_fov, float aspect, const math::box& box, float margin ) noexcept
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
