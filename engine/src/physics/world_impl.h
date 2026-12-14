#pragma once

// physics_world の中身(engine/src/physics だけが読む)。役割ごとの型をつなぎ、フレームの順に呼ぶ:
//   jolt_system   : Jolt の PhysicsSystem(レイヤー、接触、一時領域)
//   body_store    : 物体の作成・作り直し・削除
//   body_motion   : kinematic を目標へ動かす、dynamic のトランスフォームを読む
//   parent_links  : 親を持つ物体とキャラクター(親を追う、ローカルに直して書き戻す)
//   characters    : キャラクター
//   sensors       : センサー(collider::sensor。物体を作らず、ステップごとに形の中を調べる)
// ファイル: physics_world.cpp(作成と破棄、シグナル、公開の関数と問い合わせ)、world_step.cpp(1 フレームの流れ)

#include "ne/physics/physics_world.h"

#include "ne/scene/scene.h"

#include "body_motion.h"
#include "body_store.h"
#include "characters.h"
#include "context_impl.h"
#include "parent_links.h"
#include "jolt_system.h"
#include "sensors.h"
#include "states.h"

#include <entt/signal/sigh.hpp>

#include <vector>

namespace ne::physics
{
    struct physics_world::impl
    {
        using body_state = detail::body_state;
        using character_state = detail::character_state;

        impl( context::impl& context_, scene::scene& scene_, const world_desc& desc_ );
        ~impl();

        // --- シグナル(ゲームスレッド。physics_world.cpp)。記録(record_*)と、消える前の後片付け(release_*)だけを行う ---
        void record_rebuild( entt::registry&, entt::entity e );   // collider / rigid_body / character_controller が変わった
        // T の追加・変更・削除を record_rebuild() に送る
        template <class T>
        void watch_rebuild()
        {
            connections.emplace_back( registry.on_construct<T>().template connect<&impl::record_rebuild>( *this ) );
            connections.emplace_back( registry.on_update<T>().template connect<&impl::record_rebuild>( *this ) );
            connections.emplace_back( registry.on_destroy<T>().template connect<&impl::record_rebuild>( *this ) );
        }
        void record_move( entt::registry&, entt::entity e );
        void release_body( entt::registry&, entt::entity e );
        void release_character( entt::registry&, entt::entity e );
        void release_sensed( entt::registry&, entt::entity e );   // transform が消える: センサーの中から外す(exit は次の update() に出る)

        // --- 1 フレーム(world_step.cpp) ---
        void update( const scene::simulation_frame& frame );
        void apply_changes();     // 記録した変化を反映する: apply_moves → 作り直し → 消す物体を消す
        void apply_moves();       // 動かされたもの: 物体とキャラクターを新しいトランスフォームへ(スケールが変われば作り直しへ)
        void rebuild( entt::entity e, detail::body_store::batch& added );
        void follow_parents();    // static / kinematic の子: 親が動いてワールドのトランスフォームが変わったら、物体を動かす
        void step( float dt, u32 index, u32 count );
        void write_back( float alpha );
        // 物体をトランスフォーム t(ワールド)へ動かす。スケールが変わったら作り直す
        void move_body( entt::entity e, body_state& state, const scene::transform& t );

        // --- 探す ---
        scene::transform pose_of( entt::entity e ) const { return scene::world_pose( registry, e ); }   // 親があれば親をたどる
        const body_state* find_body( entt::entity e ) const { return registry.valid( e ) ? registry.try_get<body_state>( e ) : nullptr; }
        const body_state* find_dynamic( entt::entity e ) const   // 速度と力を扱える物体
        {
            const body_state* state = find_body( e );
            return state != nullptr && state->kind == detail::body_kind::dynamic ? state : nullptr;
        }
        const character_state* find_character( entt::entity e ) const
        {
            return registry.valid( e ) ? registry.try_get<character_state>( e ) : nullptr;
        }
        // 問い合わせで除く物体(物体か、キャラクターの内側の物体。無ければ無効な ID)
        JPH::BodyID ignored( entt::entity e ) const
        {
            if( e == entt::null )
            {
                return JPH::BodyID();
            }
            if( const body_state* state = find_body( e ) )
            {
                return state->id;
            }
            const character_state* ch = find_character( e );
            return ch != nullptr ? ch->character->GetInnerBodyID() : JPH::BodyID();
        }

        entt::registry& registry;
        detail::jolt_system jolt;   // 下の型が参照するので先に宣言する(後に破棄される)
        detail::body_store bodies;
        detail::body_motion motion;
        detail::parent_links parents;
        detail::characters characters;
        detail::sensors sensors;

        scene::change_set moved;              // transform が patch された(apply_moves() で反映する)
        std::vector<contact_event> events;   // 直前の update() の接触のイベント
        physics_statistics stats;
        bool writing = false;                // 書き戻しの間(自分の patch を記録しない)
        std::vector<entt::scoped_connection> connections;   // 最後に宣言する(先に外れる)
    };
}
