#pragma once

// 登録したコンポーネント(component_registry)の付け外しと patch で、変わったエンティティを記録する。
// エディタが「表示している値を求め直すか」を決めるのに使う(毎フレーム比べずに、変わったときだけ求め直す)。
//
//   scene::component_changes changes( registry, components );
//   ...                                  // ゲームのコード・ギズモ・物理の書き戻しなどが patch する
//   if( changes.contains( e ) ) { ... }  // e が変わった(消えたものも入る)
//   changes.clear();
//
// - 直接書いて patch しなかった値は記録されない(エンジンの決まりどおり、書いたら patch で知らせる)
// - registry はこれより長く生きること(破棄のときに接続を外す)。登録はこれを作る前に済ませる

#include "ne/scene/component_registry.h"
#include "ne/scene/entity_set.h"

#include <entt/entity/registry.hpp>

#include <vector>

namespace ne::scene
{
    class component_changes : non_copyable
    {
    public:
        component_changes( entt::registry& registry, const component_registry& components )
        {
            for( const component_info& c : components.components() )
            {
                c.watch( registry, m_changed, m_connections );
            }
        }

        bool empty() const noexcept { return m_changed.empty(); }
        bool contains( entt::entity e ) const noexcept { return m_changed.contains( e ); }
        const change_set& entities() const noexcept { return m_changed; }
        void clear() noexcept { m_changed.clear(); }

    private:
        change_set m_changed;   // 接続より先に作り、後で壊す
        std::vector<entt::scoped_connection> m_connections;
    };
}
