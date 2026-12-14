#include "parent_links.h"

#include "ne/core/log.h"
#include "ne/scene/entity_set.h"
#include "ne/scene/hierarchy.h"

#include "states.h"

#include <glm/gtc/matrix_inverse.hpp>

namespace ne::physics::detail
{
    void parent_links::track( entt::entity e )
    {
        if( scene::parent_of( m_registry, e ) != entt::null )
        {
            scene::add_unique( m_parented, e );
            return;
        }
        m_parented.remove( e );
    }

    void parent_links::forget( entt::entity e )
    {
        m_parented.remove( e );
    }

    bool parent_links::write_world_pose( entt::entity e, const glm::vec3& position, const std::optional<glm::quat>& rotation )
    {
        glm::vec3 local_position = position;
        std::optional<glm::quat> local_rotation = rotation;
        if( const entt::entity parent = scene::parent_of( m_registry, e ); parent != entt::null )
        {
            const glm::mat4 parent_world = scene::world_matrix( m_registry, parent );
            const scene::transform parent_pose = scene::decompose( parent_world );
            if( !m_warned_parent_scale && glm::any( glm::greaterThan( glm::abs( parent_pose.scale - parent_pose.scale.x ), glm::vec3( 1e-4f ) ) ) )
            {
                log_warning( "物理: 動く物体の親のスケールが軸ごとに違います。ローカルに直すときに誤差が出ます" );
                m_warned_parent_scale = true;
            }
            local_position = glm::vec3( glm::inverse( parent_world ) * glm::vec4( position, 1.0f ) );
            if( rotation )
            {
                local_rotation = glm::normalize( glm::inverse( parent_pose.rotation ) * *rotation );
            }
        }
        const scene::transform& t = m_registry.get<scene::transform>( e );
        if( t.position == local_position && ( !local_rotation || t.rotation == *local_rotation ) )
        {
            return false;
        }
        m_registry.patch<scene::transform>( e, [ & ]( scene::transform& changed ) {
            changed.position = local_position;
            if( local_rotation )
            {
                changed.rotation = *local_rotation;
            }
        } );
        return true;
    }
}
