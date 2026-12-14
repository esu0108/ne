#pragma once

// 物体の作成・作り直し・削除(collider と rigid_body から Jolt の物体を作る)。engine/src/physics の中だけで読む

#include "ne/physics/components.h"
#include "ne/scene/entity_set.h"

#include "context_impl.h"
#include "jolt_system.h"
#include "states.h"

#include <entt/entity/registry.hpp>
#include <entt/entity/sparse_set.hpp>

#include <vector>

namespace ne::physics::detail
{
    // 基本の形を作る(メッシュは physics::context が作るので nullptr を返す)
    JPH::RefConst<JPH::Shape> make_shape( const shape& s, const glm::vec3& scale );

    class body_store
    {
    public:
        // まとめて加える物体(加えるときに起こすかどうかで分ける)
        struct batch
        {
            std::vector<JPH::BodyID> inactive;
            std::vector<JPH::BodyID> active;
        };

        body_store( entt::registry& registry, context::impl& meshes, jolt_system& jolt, u32 max_bodies );

        // 作り直す一覧に入れる(collider / rigid_body / character_controller が変わった、スケールが変わった)
        void mark( entt::entity e ) { m_pending.add( e ); }
        // メッシュの形を待っているもののうち、できた(か失敗した)ものを作り直す一覧へ移す
        void collect_ready_meshes();
        // 作り直す一覧を取り出して空にする
        std::vector<entt::entity> take_pending();

        // e の collider から物体を作り、body_state を付けて batch に入れる(作れなければ false。メッシュの形を待つものも false)
        bool create( entt::entity e, batch& added );
        // batch の物体をシーンに加える
        void add( batch& added );

        // 物体が破棄された(body_state が外れた)。物体は destroy_removed() でまとめて消す
        void forget( JPH::BodyID id ) { m_removed.push_back( id ); }
        void destroy_removed();

    private:
        entt::registry& m_registry;
        context::impl& m_meshes;   // メッシュの形のストレージ
        jolt_system& m_jolt;
        u32 m_max_bodies;
        scene::change_set m_pending;   // 作り直すエンティティ
        scene::change_set m_waiting;   // メッシュの形ができるのを待っているエンティティ
        std::vector<JPH::BodyID> m_removed;
        bool m_warned_body_limit = false;
    };
}
