#include "ne/app/physics_module.h"

#include "ne/app/runtime.h"
#include "ne/physics/components.h"
#include "ne/physics/context.h"
#include "ne/physics/physics_world.h"

namespace ne::app
{
    result<std::unique_ptr<runtime_module>> physics_module::create( runtime& rt )
    {
        physics::register_components( rt.components() );
        auto made_context = physics::context::create( { .assets = &rt.assets(), .jobs = &rt.jobs() } );
        if( !made_context )
        {
            return made_context.error();
        }
        auto made_world = physics::physics_world::create( **made_context, rt.scene() );
        if( !made_world )
        {
            return made_world.error();
        }
        physics::register_systems( rt.schedule(), **made_world );
        return std::unique_ptr<runtime_module>( new physics_module( std::move( made_context ).value(), std::move( made_world ).value() ) );
    }

    const module_type physics_module::type{ "ne.physics", &physics_module::create };

    physics_module::physics_module( std::unique_ptr<physics::context> made_context, std::unique_ptr<physics::physics_world> made_world )
        : m_context( std::move( made_context ) ), m_world( std::move( made_world ) )
    {
    }

    physics_module::~physics_module()
    {
        m_world.reset();   // context より先に
    }

    void physics_module::release_scene() { m_world.reset(); }

    scene::camera_obstruction physics_module::camera_obstruction()
    {
        return [ this ]( const glm::vec3& from, const glm::vec3& to, float radius, entt::entity ignore ) {
            const glm::vec3 displacement = to - from;
            if( !m_world || glm::dot( displacement, displacement ) < 1e-8f )
            {
                return 1.0f;
            }
            scene::transform start;
            start.position = from;
            const std::optional<physics::shape_hit> hit =
                m_world->cast( physics::sphere_shape{ radius }, start, displacement, physics::query_filter{ .ignore = ignore } );
            return hit ? hit->fraction : 1.0f;
        };
    }
}
