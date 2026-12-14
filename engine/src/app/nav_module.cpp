#include "ne/app/nav_module.h"

#include "ne/app/runtime.h"
#include "ne/nav/components.h"
#include "ne/nav/nav_world.h"
#include "ne/nav/nav_mesh.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/frame_schedule.h"
#include "ne/scene/scene.h"

namespace ne::app
{
    namespace
    {
        result<std::unique_ptr<runtime_module>> create_nav_module( runtime& rt )
        {
            return std::unique_ptr<runtime_module>( std::make_unique<nav_module>( rt ) );
        }
    }

    const module_type nav_module::type{ "ne.nav", &create_nav_module };

    struct nav_module::impl
    {
        explicit impl( runtime& rt ) : meshes( rt.assets(), rt.jobs() ) {}
        nav::nav_mesh_assets meshes;
        nav::nav_world world;
    };

    nav_module::nav_module( runtime& rt ) : m_impl( std::make_unique<impl>( rt ) )
    {
        nav::register_components( rt.components() );
        rt.components().types().asset_loader<nav::nav_mesh>( [ this ]( const guid& id ) { return m_impl->meshes.load( id ); } );
        rt.schedule().add( scene::frame_stage::game, [ this, &rt ]( const scene::frame_info& frame ) {
            m_impl->world.update( rt.scene().registry(), frame.delta_time, &rt.jobs() );
        } );
    }

    nav::nav_world& nav_module::world() noexcept { return m_impl->world; }

    nav_module::~nav_module() = default;

    void nav_module::update_assets() { m_impl->meshes.update(); }
    u32 nav_module::loading_count() const { return m_impl->meshes.loading_count(); }
    u64 nav_module::asset_revision() const { return m_impl->meshes.revision(); }
    void nav_module::clear_scene() { m_impl->world.clear(); }
}
