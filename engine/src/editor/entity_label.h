#pragma once

// エディタが見せるエンティティの名前(ヒエラルキー・インスペクタ・ステータスバー)

#include "ne/scene/components.h"

#include <entt/entt.hpp>

#include <format>
#include <string>

namespace ne::editor
{
    // scene::entity_name。無ければ "#番号"
    inline std::string entity_label( const entt::registry& registry, entt::entity e )
    {
        const scene::entity_name* name = registry.valid( e ) ? registry.try_get<scene::entity_name>( e ) : nullptr;
        if( name != nullptr && !name->value.empty() )
        {
            return name->value;
        }
        return std::format( "#{}", entt::to_entity( e ) );
    }
}
