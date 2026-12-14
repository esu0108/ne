#pragma once

// anim::pose を書く唯一のエントリポイント(anim の実装だけが使う。公開の型はフィールドが private で、作るには鍵が要る)

#include "ne/anim/components.h"

#include <entt/entity/registry.hpp>

namespace ne::anim::detail
{
    struct pose_access
    {
        // 無ければ作る
        static pose_data& data( entt::registry& registry, entt::entity entity )
        {
            pose* p = registry.try_get<pose>( entity );
            return ( p ? *p : registry.emplace<pose>( entity, engine_component_key<pose_access>{} ) ).m_data;
        }
    };
}
