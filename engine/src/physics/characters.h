#pragma once

// キャラクター(Jolt の CharacterVirtual)。状態は registry の character_state。engine/src/physics の中だけで読む

#include "jolt_system.h"
#include "states.h"

#include <entt/entity/registry.hpp>

namespace ne::physics::detail
{
    ground_state to_ground_state( JPH::CharacterBase::EGroundState state );

    class characters
    {
    public:
        characters( entt::registry& registry, jolt_system& jolt ) : m_registry( registry ), m_jolt( jolt ) {}

        void create( entt::entity e );   // character_controller から作り、character_state を付ける
        // ユーザーが動かした(足元のワールドの位置)。向きだけを変えた patch は瞬間移動ではない
        void teleport( character_state& state, const glm::vec3& position );
        // character_input から速度を決めて動かす(Jolt の CharacterVirtual::ExtendedUpdate の説明どおり)
        void step( float dt );

    private:
        entt::registry& m_registry;
        jolt_system& m_jolt;
    };
}
