#pragma once

// センサー(collider::sensor): Jolt の物体は作らず、ステップごとに形の中を問い合わせて、入ったもの・出たものを数える。
// 物体を押し返さず、レイキャストなどの問い合わせにも当たらない(物体が無いので)。engine/src/physics だけが読む

#include "ne/physics/collision.h"

#include "jolt_system.h"
#include "states.h"

#include <entt/entity/registry.hpp>

#include <span>
#include <vector>

namespace ne::physics::detail
{
    class sensors
    {
    public:
        sensors( entt::registry& registry, const jolt_system& jolt ) : m_registry( registry ), m_jolt( jolt ) {}

        // e をセンサーにする(collider::sensor が立った。中身はそのまま)。形がメッシュならセンサーにせず警告する。
        // rigid_body が付いていれば、使わないことを警告する
        void track( entt::entity e );
        // e をセンサーから外す(collider が外れた・sensor が下りた)。中にあったものは exit を出す
        void forget( entt::entity e );
        // e が消える: すべてのセンサーの中から外し、exit を次の update() のイベントに入れる
        // (update() の外で消えても、sensor_overlaps() が消えたエンティティを返さない)
        void release( entt::entity e );

        // update() の初め: 前の update() のイベントを捨て、その後(update() の外)で出た exit を入れる
        void begin_update();
        // 1 ステップの後: センサーの形の中を調べ、入ったもの・出たもののイベントを足す
        void step();

        const std::vector<sensor_event>& events() const noexcept { return m_events; }
        std::span<const entt::entity> inside( entt::entity e ) const;

    private:
        // 形の中の物(dynamic・kinematic・キャラクター。layer と当たるレイヤーの物だけ)を found に入れる(エンティティの番号の順)
        void collect( entt::entity sensor, std::vector<entt::entity>& found );
        // 前の中身 before と今の中身 after の差をイベントにする
        void compare( entt::entity sensor, std::span<const entt::entity> before, std::span<const entt::entity> after );

        entt::registry& m_registry;
        const jolt_system& m_jolt;
        std::vector<sensor_event> m_events;    // 直前の update() の分
        std::vector<sensor_event> m_pending;   // update() の外で出た exit(次の update() の初めに m_events へ)
        std::vector<JPH::BodyID> m_ids;       // 作業用
        std::vector<entt::entity> m_found;
    };
}
