#pragma once
// hierarchy_panel.cpp と hierarchy_input.cpp で共有する、行の大きさと要素

#include "hierarchy_panel.h"

#include "ne/scene/hierarchy.h"

namespace ne::editor
{
    namespace hierarchy_rows
    {
        inline constexpr float row_height = 22.0f;   // 論理ピクセル
        inline constexpr float indent = 14.0f;
        inline constexpr float row_padding = 4.0f;
        inline constexpr float arrow_size = 16.0f;

        // e が ancestor か、その子孫
        inline bool descends_from( const entt::registry& registry, entt::entity e, entt::entity ancestor )
        {
            for( ; e != entt::null; e = scene::parent_of( registry, e ) )
            {
                if( e == ancestor )
                {
                    return true;
                }
            }
            return false;
        }
    }

    // 項目の要素: 行 → [ ▸ / ▾ のコンテナ(アイコン 2 つ) | 名前 | 添える文字 ]
    struct hierarchy_panel::row_nodes
    {
        ui::node arrow, collapsed, open, label, detail;

        row_nodes( const ui::document& doc, ui::node item )
            : arrow( doc.first_child( item ) ),
              collapsed( doc.first_child( arrow ) ),
              open( doc.next_sibling( collapsed ) ),
              label( doc.next_sibling( arrow ) ),
              detail( doc.next_sibling( label ) )
        {
        }
    };
}
