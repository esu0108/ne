#pragma once

// 選んだものの扱い(エディタのツール)。

#include "ne/core/types.h"

#include <entt/entity/registry.hpp>

#include <span>
#include <unordered_set>
#include <vector>

namespace ne::editor
{
    // 選んでいるエンティティ(エディタのツールが分け合う: ヒエラルキー・インスペクタ・ギズモ・クリックで選ぶ・輪郭線)。
    // いくつか選べる。entity() は主(最後に選んだもの。ギズモの中心、インスペクタで見せるもの)。
    // revision() は選んだものが変わるたびに増える(ヒエラルキーは、自分の外で変わったら親を開いて見える所までスクロールする)
    class selection
    {
    public:
        entt::entity entity() const noexcept { return m_primary; }
        std::span<const entt::entity> entities() const noexcept { return m_entities; }   // 選んだエンティティ(選んだ順。最後が主)
        bool empty() const noexcept { return m_entities.empty(); }
        std::size_t size() const noexcept { return m_entities.size(); }
        bool contains( entt::entity e ) const noexcept { return m_lookup.contains( e ); }

        // e だけを選ぶ(entt::null なら空にする)
        void select( entt::entity e );
        // あれば外し(主なら残りの最後が主)、無ければ足して主にする(Ctrl+クリック)
        void toggle( entt::entity e );
        // 足して主にする(選んでいれば主にするだけ)
        void add( entt::entity e );
        // chosen_entities を選ぶ(並びの順。重なりと null は除く)。chosen_primary が含まれればそれを、無ければ最後を主にする
        void set( std::span<const entt::entity> chosen_entities, entt::entity chosen_primary = entt::null );
        void clear() { select( entt::null ); }
        // 消されたエンティティを選択から外す(毎フレーム、ツールを動かす前に呼ぶ)
        void validate( const entt::registry& registry );
        // 動かす・消す・複製するもの: 選んだもののうち、先祖を選んでいないもの(選んだ順)
        std::vector<entt::entity> roots( const entt::registry& registry ) const;

        u64 revision() const noexcept { return m_revision; }

    private:
        void changed() noexcept { ++m_revision; }

        std::vector<entt::entity> m_entities;
        std::unordered_set<entt::entity> m_lookup;
        entt::entity m_primary = entt::null;
        u64 m_revision = 0;
    };

    // 選んだものの輪郭線(描画の機能 ne.outline、render::selection_outline)で光らせるエンティティ: selected と、その子孫のうち
    // メッシュを持つもの(プレハブのルートや親のグループを選べば、中の物がまとめて光る)。selected が無ければ空
    std::vector<entt::entity> outline_targets( const entt::registry& registry, entt::entity selected );
    // 輪郭を描くエンティティ(outline_targets() を選んだもの全部に。重なりは 1 つ)
    std::vector<entt::entity> outline_targets_of( const entt::registry& registry, const selection& selected );
}
