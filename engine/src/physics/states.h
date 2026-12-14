#pragma once

// physics_world が registry に置く状態の型(engine/src/physics だけが使う)

#include "ne/scene/components.h"

#include "jolt.h"

#include <vector>


namespace ne::physics::detail
{
    enum class body_kind : u8
    {
        static_body,
        kinematic,
        dynamic,
    };

    // エンティティごとの物体の状態
    struct body_state
    {
        JPH::BodyID id;
        body_kind kind = body_kind::static_body;
        glm::vec3 scale = glm::vec3( 1.0f );   // 形に掛けたスケール(transform のスケールが変わったら作り直す)
        scene::transform previous;             // dynamic: 前のステップのトランスフォーム / kinematic: 前の目標
        scene::transform current;              // dynamic: 最後のステップのトランスフォーム / kinematic: 目標
        bool target_changed = false;           // kinematic: 目標が変わり、まだ動かしていない
        bool kinematic_moving = false;         // kinematic: 前のステップで動かした(速度を 0 に戻す必要がある)
    };

    // エンティティごとのセンサーの状態(collider::sensor。Jolt の物体は作らない)
    struct sensor_state
    {
        std::vector<entt::entity> inside;   // 中にある物(エンティティの番号の順)
    };

    // エンティティごとのキャラクターの状態
    struct character_state
    {
        JPH::Ref<JPH::CharacterVirtual> character;
        glm::vec3 previous = glm::vec3( 0.0f );   // 前のステップの足元の位置
        glm::vec3 current = glm::vec3( 0.0f );    // 最後のステップの足元の位置
        glm::vec3 written = glm::vec3( 0.0f );    // 最後に書いたワールドの位置(向きだけの patch を瞬間移動と区別する)
        float step_height = 0.0f;
        JPH::ObjectLayer layer = 0;
    };
}
