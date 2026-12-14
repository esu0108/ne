#include "ne/app/lightmap_module.h"

#include "ne/app/runtime.h"
#include "ne/render/gpu_mesh.h"
#include "ne/render/render_feature.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"

#include <entt/entity/registry.hpp>
#include <glm/glm.hpp>

#include <cmath>

namespace ne::app
{
    namespace
    {
        result<std::unique_ptr<runtime_module>> create_lightmap_module( runtime& rt )
        {
            return std::unique_ptr<runtime_module>( std::make_unique<lightmap_module>( rt ) );
        }

        // 静的な物で、ライトマップの UV があるかもしれないもの(メッシュの中身はまだ見ない)
        const scene::mesh_renderer* lightmap_candidate( const entt::registry& registry, entt::entity entity )
        {
            const auto* renderer = registry.try_get<scene::mesh_renderer>( entity );
            if( renderer == nullptr || !renderer->static_object || !( renderer->lightmap_scale > 0.0f ) || !registry.all_of<scene::world_transform>( entity ) )
            {
                return nullptr;
            }
            return renderer;
        }

        bool has_lightmap_uvs( const render::gpu_mesh& mesh ) noexcept { return static_cast<bool>( mesh.lightmap_uvs ); }

        // 表面積の倍率(拡大の行列式の 2/3 乗。均一な拡大 s なら s²)
        float area_scale( const glm::mat4& matrix )
        {
            const float volume = std::fabs( glm::determinant( glm::mat3( matrix ) ) );
            return std::pow( volume, 2.0f / 3.0f );
        }
    }

    const module_type lightmap_module::type{ "ne.lightmaps", &create_lightmap_module };

    lightmap_module::lightmap_module( runtime& rt ) : m_assets( rt.device(), rt.assets(), rt.jobs() )
    {
        register_lightmap_components( rt.components() );
        rt.components().types().asset_loader<render::gpu_lightmap>( [ this ]( const guid& id ) { return m_assets.load( id ); } );
    }

    void register_lightmap_components( scene::component_registry& components )
    {
        components.component<scene::lightmaps>( "lightmaps", { .marker = true } )
            .field<&scene::lightmaps::texels_per_meter>( "texels_per_meter" )
            .field<&scene::lightmaps::page_resolution>( "page_resolution" )
            .field<&scene::lightmaps::data>( "data" )
            .field<&scene::lightmaps::enabled>( "enabled" );
        components.component<scene::lightmap_instance>( "lightmap_instance" )
            .field<&scene::lightmap_instance::page>( "page" )
            .field<&scene::lightmap_instance::scale_offset>( "scale_offset" );
    }

    void lightmap_module::extract( const module_extract_context& context )
    {
        m_views[ context.packet_index ] = scene_lightmap( context.registry );
    }

    void lightmap_module::update_assets()
    {
        m_assets.update();
    }

    void lightmap_module::prepare_view( u32 packet_index, render::render_view& view )
    {
        if( const render::lightmap_asset& lightmap = m_views[ packet_index ] )
        {
            view.parameters.set( render::lightmap_view{ .lightmap = lightmap } );
        }
    }

    u32 lightmap_module::loading_count() const
    {
        return m_assets.loading_count();
    }

    u64 lightmap_module::asset_revision() const
    {
        return m_assets.revision();
    }

    render::lightmap_asset scene_lightmap( const entt::registry& registry )
    {
        for( const auto [ entity, settings ] : registry.view<scene::lightmaps>().each() )
        {
            if( settings.enabled && settings.data )
            {
                return settings.data;
            }
        }
        return {};
    }

    bool uses_lightmap( const entt::registry& registry, entt::entity entity )
    {
        const scene::mesh_renderer* renderer = lightmap_candidate( registry, entity );
        const render::gpu_mesh* mesh = renderer != nullptr ? renderer->mesh.get() : nullptr;
        return mesh != nullptr && has_lightmap_uvs( *mesh );
    }

    lightmap_layout plan_lightmaps( const entt::registry& registry, const scene::lightmaps& settings )
    {
        lightmap_layout layout;
        std::vector<render::lightmap_request> requests;
        for( const entt::entity entity : registry.view<scene::mesh_renderer>() )
        {
            const scene::mesh_renderer* renderer = lightmap_candidate( registry, entity );
            if( renderer == nullptr )
            {
                continue;
            }
            const render::gpu_mesh* mesh = renderer->mesh.get();
            if( mesh == nullptr )
            {
                layout.loading += renderer->mesh.failed() ? 0u : 1u;
                continue;
            }
            if( !has_lightmap_uvs( *mesh ) )
            {
                continue;
            }
            const glm::mat4& matrix = registry.get<scene::world_transform>( entity ).matrix();
            requests.push_back( { .surface_area = mesh->lightmap.surface_area * area_scale( matrix ), .scale = renderer->lightmap_scale } );
            layout.targets.push_back( { .entity = entity, .placement = {} } );
        }
        const render::lightmap_atlas atlas = render::pack_lightmaps(
            requests, { .texels_per_meter = settings.texels_per_meter, .page_size = settings.page_resolution, .min_size = render::lightmap_atlas_settings{}.min_size } );
        for( std::size_t i = 0; i < layout.targets.size(); ++i )
        {
            layout.targets[ i ].placement = atlas.placements[ i ];
        }
        layout.page_count = atlas.page_count;
        return layout;
    }
}
