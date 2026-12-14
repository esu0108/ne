#pragma once

// 物体の動き: kinematic を目標へ動かし、dynamic のステップごとのトランスフォームを読んで補間に使う。engine/src/physics の中だけで読む

#include "ne/scene/components.h"

#include "jolt_system.h"
#include "states.h"

#include <entt/entity/registry.hpp>
#include <entt/entity/sparse_set.hpp>

#include <span>
#include <vector>

namespace ne::physics::detail
{
    class body_motion
    {
    public:
        body_motion( entt::registry& registry, jolt_system& jolt );

        void add( entt::entity e, body_kind kind );   // 物体を作った(kinematic と dynamic を追う)
        void forget( entt::entity e );                // 物体が破棄された

        // 物体をトランスフォーム t(ワールド。スケールは物体と同じ)へ動かす。static と dynamic は瞬間移動、kinematic は目標にする
        void move( entt::entity e, body_state& state, const scene::transform& t );

        // --- ステップ ---
        void move_kinematics( float dt, u32 index, u32 count );   // 前の目標から新しい目標へ、ステップごとに少しずつ動かす
        void read_dynamic_bodies();                               // 動いている dynamic のトランスフォームを読む(眠ったものは対象から外す)
        void finish_kinematic_targets();                          // ステップを回したフレームの終わり: 目標に着いたことにする

        // --- 書き戻し ---
        const entt::sparse_set& moving() const noexcept { return m_tracked; }   // 補間して書き戻す dynamic(動いている)
        bool is_moving( entt::entity e ) const noexcept { return m_tracked.contains( e ); }
        std::span<const entt::entity> settled() const noexcept { return m_settled; }   // このフレームに眠ったもの(最後のトランスフォームを1回書く)
        void clear_settled() noexcept { m_settled.clear(); }

    private:
        entt::registry& m_registry;
        jolt_system& m_jolt;
        entt::sparse_set m_tracked;      // dynamic のうち、補間して書き戻すもの
        entt::sparse_set m_kinematics;   // kinematic のエンティティ
        std::vector<entt::entity> m_settling;
        std::vector<entt::entity> m_settled;
        JPH::BodyIDVector m_active_ids;
    };
}
