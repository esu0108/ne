#include "ne/editor/asset_placement.h"

#include "ne/core/utf8.h"
#include "ne/render/gpu_mesh.h"
#include "ne/scene/components.h"
#include "ne/scene/prefab.h"

#include <algorithm>
#include <filesystem>
#include <iterator>

namespace ne::editor
{
    namespace
    {
        // asset::asset<T> を GUID で読む(読み込みの関数が無ければ無し)
        template <class T>
        std::optional<asset::asset<T>> load( const scene::component_registry& components, const guid& id )
        {
            const reflect::type_info* type = components.types().find<asset::asset<T>>();
            if( type == nullptr || !type->asset_load )
            {
                return std::nullopt;
            }
            asset::asset<T> loaded;
            type->asset_load( &loaded, id );
            return loaded;
        }
    }

    bool is_placeable( const asset::asset_entry* entry ) noexcept
    {
        return entry != nullptr && std::ranges::find( placeable_types, std::string_view( entry->type ) ) != placeable_types.end();
    }

    std::vector<const asset::asset_entry*> placeable_assets( const asset::asset_database& database )
    {
        const std::vector<const asset::asset_entry*> entries = database.entries();
        std::vector<const asset::asset_entry*> out;
        for( const std::string_view type : placeable_types )
        {
            std::ranges::copy_if( entries, std::back_inserter( out ), [ & ]( const asset::asset_entry* e ) { return e->type == type; } );
        }
        return out;
    }

    std::optional<entt::entity> place_asset( entt::registry& registry, const scene::component_registry& components, const asset::asset_entry& entry )
    {
        const std::string name = path_to_utf8( utf8_to_path( entry.source ).stem() );
        if( entry.type == scene::scene_document::asset_type )
        {
            std::optional<scene::scene_asset> prefab = load<scene::scene_document>( components, entry.id );
            if( !prefab )
            {
                return std::nullopt;
            }
            const entt::entity root = scene::place_prefab( registry, *prefab );
            registry.emplace<scene::entity_name>( root, name );
            return root;
        }
        if( entry.type == asset::mesh_format::asset_type )
        {
            std::optional<asset::asset<render::gpu_mesh>> mesh = load<render::gpu_mesh>( components, entry.id );
            if( !mesh )
            {
                return std::nullopt;
            }
            const entt::entity e = registry.create();
            registry.emplace<scene::entity_name>( e, name );
            registry.emplace<scene::transform>( e );
            registry.emplace<scene::mesh_renderer>( e, scene::mesh_renderer{ .mesh = std::move( *mesh ) } );
            return e;
        }
        return std::nullopt;
    }
}
