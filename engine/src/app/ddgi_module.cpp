#include "ne/app/ddgi_module.h"

#include "ne/app/runtime.h"
#include "ne/render/render_feature.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"

#include <entt/entity/registry.hpp>

namespace ne::app
{
    namespace
    {
        result<std::unique_ptr<runtime_module>> create_ddgi_module( runtime& rt )
        {
            return std::unique_ptr<runtime_module>( std::make_unique<ddgi_module>( rt ) );
        }
    }

    const module_type ddgi_module::type{ "ne.ddgi", &create_ddgi_module };

    ddgi_module::ddgi_module( runtime& rt ) : m_assets( rt.assets(), rt.jobs() ), m_bricks( rt.assets(), rt.jobs() )
    {
        scene::component_registry& components = rt.components();
        components.types().enumeration<scene::ddgi_mode>( "ddgi_mode", { { "baked", scene::ddgi_mode::baked },
                                                                         { "dynamic", scene::ddgi_mode::dynamic } } );
        components.component<scene::ddgi_volume>( "ddgi_volume", { .marker = true } )
            .field<&scene::ddgi_volume::size>( "size" )
            .field<&scene::ddgi_volume::mode>( "mode" )
            .field<&scene::ddgi_volume::probes>( "probes" )
            .field<&scene::ddgi_volume::enabled>( "enabled" );
        components.types().asset_loader<render::ddgi_data>( [ this ]( const guid& id ) { return m_assets.load( id ); } );
    }

    void ddgi_module::extract( const module_extract_context& context )
    {
        ddgi_volumes_from( context.registry, m_volumes[ context.packet_index ] );
    }

    void ddgi_module::update_assets()
    {
        m_assets.update();
        m_bricks.update();
    }

    void ddgi_module::prepare_view( u32 packet_index, render::render_view& view )
    {
        if( const std::vector<render::ddgi_volume>& volumes = m_volumes[ packet_index ]; !volumes.empty() )
        {
            view.parameters.set( render::ddgi_volumes{ .volumes = volumes, .bricks = &m_bricks } );
        }
    }

    u32 ddgi_module::loading_count() const
    {
        return m_assets.loading_count() + m_bricks.loading_count();
    }

    u64 ddgi_module::asset_revision() const
    {
        return m_assets.revision() + m_bricks.revision();
    }

    void ddgi_volumes_from( const entt::registry& registry, std::vector<render::ddgi_volume>& out )
    {
        out.clear();
        for( const auto [ entity, volume ] : registry.view<scene::ddgi_volume>().each() )
        {
            if( volume.enabled && registry.all_of<scene::transform>( entity ) )
            {
                out.push_back( { .key = entt::to_integral( entity ),
                                 .world = scene::world_matrix( registry, entity ),
                                 .size = volume.size,
                                 .mode = volume.mode,
                                 .probes = volume.probes } );
            }
        }
    }

    std::vector<render::ddgi_volume> ddgi_volumes_from( const entt::registry& registry )
    {
        std::vector<render::ddgi_volume> out;
        ddgi_volumes_from( registry, out );
        return out;
    }
}
