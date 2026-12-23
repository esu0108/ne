#include "ne/app/irradiance_volume_module.h"

#include "ne/app/runtime.h"
#include "ne/render/render_feature.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/components.h"

#include <entt/entity/registry.hpp>

namespace ne::app
{
    namespace
    {
        result<std::unique_ptr<runtime_module>> create_irradiance_volume_module( runtime& rt )
        {
            return std::unique_ptr<runtime_module>( std::make_unique<irradiance_volume_module>( rt ) );
        }
    }

    const module_type irradiance_volume_module::type{ "ne.irradiance_volume", &create_irradiance_volume_module };

    irradiance_volume_module::irradiance_volume_module( runtime& rt ) : m_assets( rt.assets(), rt.jobs() )
    {
        scene::component_registry& components = rt.components();
        components.component<scene::irradiance_volume>( "irradiance_volume", { .marker = true } )
            .field<&scene::irradiance_volume::size>( "size" )
            .field<&scene::irradiance_volume::coarse_spacing>( "coarse_spacing" )
            .field<&scene::irradiance_volume::fine_spacing>( "fine_spacing" )
            .field<&scene::irradiance_volume::surface_distance>( "surface_distance" )
            .field<&scene::irradiance_volume::data>( "data" )
            .field<&scene::irradiance_volume::enabled>( "enabled" );
        components.types().asset_loader<render::irradiance_volume_data>( [ this ]( const guid& id ) { return m_assets.load( id ); } );
    }

    void irradiance_volume_module::extract( const module_extract_context& context )
    {
        std::vector<render::irradiance_volume_asset>& out = m_volumes[ context.packet_index ];
        out.clear();
        context.registry.view<scene::irradiance_volume>().each( [ & ]( const scene::irradiance_volume& volume ) {
            if( volume.enabled && volume.data )
            {
                out.push_back( volume.data );
            }
        } );
    }

    void irradiance_volume_module::prepare_view( u32 packet_index, render::render_view& view )
    {
        if( const std::vector<render::irradiance_volume_asset>& volumes = m_volumes[ packet_index ]; !volumes.empty() )
        {
            view.parameters.set( render::irradiance_volumes{ .volumes = volumes } );
        }
    }

    void irradiance_volume_module::update_assets()
    {
        m_assets.update();
    }

    u32 irradiance_volume_module::loading_count() const
    {
        return m_assets.loading_count();
    }

    u64 irradiance_volume_module::asset_revision() const
    {
        return m_assets.revision();
    }

    render::irradiance_volume_shape irradiance_volume_shape_of( const scene::irradiance_volume& volume, const glm::mat4& world ) noexcept
    {
        return { .world = world,
                 .size = volume.size,
                 .coarse_spacing = volume.coarse_spacing,
                 .fine_spacing = volume.fine_spacing,
                 .surface_distance = volume.surface_distance };
    }
}
