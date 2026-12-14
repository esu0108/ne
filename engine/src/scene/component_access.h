#pragma once

// scene が持つコンポーネント(hierarchy、world_transform、prefab_part、prefab_attachment、file_id)を書く唯一のエントリポイント
// (scene の実装だけが使う)。公開の型はフィールドが private で、作るには鍵が要る(ne/scene/component_key.h)

#include "ne/scene/hierarchy.h"
#include "ne/scene/prefab.h"
#include "ne/scene/scene_file.h"

#include <utility>

namespace ne::scene::detail
{
    struct scene_component_access
    {
        // 無ければ作る
        static hierarchy_links& links( entt::registry& registry, entt::entity entity )
        {
            hierarchy* h = registry.try_get<hierarchy>( entity );
            return ( h ? *h : registry.emplace<hierarchy>( entity, engine_component_key{} ) ).m_links;
        }
        static const hierarchy_links& links_of( const hierarchy& h ) noexcept { return h.m_links; }
        // 持っていること
        static hierarchy_links& existing_links( entt::registry& registry, entt::entity entity ) { return registry.get<hierarchy>( entity ).m_links; }

        // 書いて on_construct / on_update を出す(scene が描画の差分に記録する)
        static void write_world( entt::registry& registry, entt::entity entity, const glm::mat4& matrix )
        {
            if( registry.all_of<world_transform>( entity ) )
            {
                registry.patch<world_transform>( entity, [ & ]( world_transform& w ) { w.m_matrix = matrix; } );
            }
            else
            {
                registry.emplace<world_transform>( entity, engine_component_key{}, matrix );
            }
        }

        // 付ける(あれば書き換える)
        static void set_prefab_part( entt::registry& registry, entt::entity entity, entt::entity instance, u64 id )
        {
            if( prefab_part* p = registry.try_get<prefab_part>( entity ) )
            {
                p->m_instance = instance;
                p->m_id = id;
                return;
            }
            registry.emplace<prefab_part>( entity, engine_component_key{}, instance, id );
        }

        static void set_prefab_attachment( entt::registry& registry, entt::entity entity, entt::entity instance, prefab_path part )
        {
            if( prefab_attachment* a = registry.try_get<prefab_attachment>( entity ) )
            {
                a->m_instance = instance;
                a->m_part = std::move( part );
                return;
            }
            registry.emplace<prefab_attachment>( entity, engine_component_key{}, instance, std::move( part ) );
        }

        static void set_file_id( entt::registry& registry, entt::entity entity, u64 value )
        {
            if( file_id* id = registry.try_get<file_id>( entity ) )
            {
                id->m_value = value;
                return;
            }
            registry.emplace<file_id>( entity, engine_component_key{}, value );
        }
    };
}
