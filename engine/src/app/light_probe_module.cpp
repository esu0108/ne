#include "ne/app/light_probe_module.h"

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
        result<std::unique_ptr<runtime_module>> create_light_probe_module( runtime& rt )
        {
            return std::unique_ptr<runtime_module>( std::make_unique<light_probe_module>( rt ) );
        }
    }

    const module_type light_probe_module::type{ "ne.light_probes", &create_light_probe_module };

    light_probe_module::light_probe_module( runtime& rt ) : m_assets( rt.assets(), rt.jobs() ), m_bricks( rt.assets(), rt.jobs() )
    {
        scene::component_registry& components = rt.components();
        components.types().enumeration<scene::light_probe_mode>( "light_probe_mode", { { "baked", scene::light_probe_mode::baked },
                                                                                       { "dynamic", scene::light_probe_mode::dynamic } } );
        components.component<scene::light_probe_volume>( "light_probe_volume", { .marker = true } )
            .field<&scene::light_probe_volume::size>( "size" )
            .field<&scene::light_probe_volume::mode>( "mode" )
            .field<&scene::light_probe_volume::probes>( "probes" )
            .field<&scene::light_probe_volume::enabled>( "enabled" );
        components.types().asset_loader<render::light_probe_data>( [ this ]( const guid& id ) { return m_assets.load( id ); } );
    }

    void light_probe_module::extract( const module_extract_context& context )
    {
        light_probe_volumes_from( context.registry, m_volumes[ context.packet_index ] );
    }

    void light_probe_module::update_assets()
    {
        m_assets.update();
        m_bricks.update();
    }

    void light_probe_module::prepare_view( u32 packet_index, render::render_view& view )
    {
        if( const std::vector<render::light_probe_volume>& volumes = m_volumes[ packet_index ]; !volumes.empty() )
        {
            view.parameters.set( render::light_probe_volumes{ .volumes = volumes, .bricks = &m_bricks } );
        }
    }

    u32 light_probe_module::loading_count() const
    {
        return m_assets.loading_count() + m_bricks.loading_count();
    }

    u64 light_probe_module::asset_revision() const
    {
        return m_assets.revision() + m_bricks.revision();
    }

    void light_probe_volumes_from( const entt::registry& registry, std::vector<render::light_probe_volume>& out )
    {
        out.clear();
        for( const auto [ entity, volume ] : registry.view<scene::light_probe_volume>().each() )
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

    std::vector<render::light_probe_volume> light_probe_volumes_from( const entt::registry& registry )
    {
        std::vector<render::light_probe_volume> out;
        light_probe_volumes_from( registry, out );
        return out;
    }
}
