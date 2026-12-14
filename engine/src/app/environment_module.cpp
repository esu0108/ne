#include "ne/app/environment_module.h"

#include "ne/app/runtime.h"
#include "ne/render/render_feature.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/components.h"

#include <entt/entity/registry.hpp>

namespace ne::app
{
    namespace
    {
        result<std::unique_ptr<runtime_module>> create_environment_module( runtime& rt )
        {
            return std::unique_ptr<runtime_module>( std::make_unique<environment_module>( rt ) );
        }
    }

    const module_type environment_module::type{ "ne.environment", &create_environment_module };

    environment_module::environment_module( runtime& rt ) : m_assets( rt.device(), rt.assets(), rt.jobs() )
    {
        scene::component_registry& components = rt.components();
        register_environment_components( components );
        components.types().asset_loader<render::gpu_environment>( [ this ]( const guid& id ) { return m_assets.load( id ); } );
    }

    void register_environment_components( scene::component_registry& components )
    {
        components.component<scene::environment_light>( "environment_light" )
            .field<&scene::environment_light::environment>( "environment" )
            .field<&scene::environment_light::intensity>( "intensity" )
            .field<&scene::environment_light::rotation>( "rotation" )
            .field<&scene::environment_light::background>( "background" )
            .field<&scene::environment_light::background_intensity>( "background_intensity" )
            .field<&scene::environment_light::background_rotation>( "background_rotation" );
        components.component<scene::environment_capture>( "environment_capture" )
            .field<&scene::environment_capture::face_size>( "face_size" )
            .field<&scene::environment_capture::near_plane>( "near_plane" )
            .field<&scene::environment_capture::file>( "file" )
            .field<&scene::environment_capture::environment>( "environment" );
    }

    void environment_module::extract( const module_extract_context& context )
    {
        m_packets[ context.packet_index ] = environment_from( context.registry );
    }

    void environment_module::update_assets()
    {
        m_assets.update();
    }

    void environment_module::prepare_view( u32 packet_index, render::render_view& view )
    {
        if( const std::optional<render::environment_lighting>& environment = m_packets[ packet_index ] )
        {
            view.parameters.set( *environment );
        }
    }

    u32 environment_module::loading_count() const
    {
        return m_assets.loading_count();
    }

    u64 environment_module::asset_revision() const
    {
        return m_assets.revision();
    }

    std::optional<render::environment_lighting> environment_from( const entt::registry& registry )
    {
        const auto environments = registry.view<scene::environment_light>();
        if( environments.begin() == environments.end() )
        {
            return std::nullopt;
        }
        const scene::environment_light& e = registry.get<scene::environment_light>( *environments.begin() );
        render::environment_lighting lighting{ .lighting = { .environment = e.environment, .intensity = e.intensity, .rotation = e.rotation } };
        if( e.background )
        {
            lighting.background = render::environment_layer{ .environment = e.background,
                                                             .intensity = e.background_intensity,
                                                             .rotation = e.background_rotation };
        }
        return lighting;
    }
}
