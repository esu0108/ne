#pragma once

// Jolt の PhysicsSystem と、それが参照するもの(レイヤーの対応、接触の受け取り、一時領域)。engine/src/physics の中だけで読む

#include "ne/physics/physics_world.h"

#include "contacts.h"
#include "jolt.h"
#include "layers.h"

#include <memory>
#include <vector>

namespace ne::physics::detail
{
    // 重なりの問い合わせで調べる物体
    enum class overlap_targets : u8
    {
        all,      // static も含めてすべて(physics_world::overlap())
        moving,   // dynamic・kinematic・キャラクターの内側の物体だけ(広域判定の「動く」レイヤー。センサー)
    };

    class jolt_system
    {
    public:
        jolt_system( const world_desc& desc, JPH::JobSystem& jobs );
        jolt_system( const jolt_system& ) = delete;
        jolt_system& operator=( const jolt_system& ) = delete;

        JPH::PhysicsSystem& system() noexcept { return *m_system; }
        const JPH::PhysicsSystem& system() const noexcept { return *m_system; }
        JPH::BodyInterface& bodies() noexcept { return m_system->GetBodyInterfaceNoLock(); }
        const JPH::BodyInterface& bodies() const noexcept { return m_system->GetBodyInterfaceNoLock(); }

        // 1 ステップ進め、そのステップの接触のイベントを events の後ろに足す
        void step( float dt, std::vector<contact_event>& events );

        // 形 s を pose に置いたとき重なる物体(レイヤー layers の論理和、ignore を除く)を out に入れる(ID の順、同じ物体は 1 回)。
        // targets で調べる物体を選ぶ。physics_world::overlap() とセンサーが使う
        void overlapping( const JPH::Shape& s, const scene::transform& pose, overlap_targets targets, u32 layers, JPH::BodyID ignore,
                          std::vector<JPH::BodyID>& out ) const;

        // キャラクターの移動が使う(物体と同じレイヤーの規則で当たる)
        const object_vs_broad_phase_filter& broad_phase_filter() const noexcept { return m_object_vs_broad_phase; }
        const object_pair_filter& pair_filter() const noexcept { return m_object_pairs; }
        JPH::TempAllocator& temp() noexcept { return m_temp; }

    private:
        JPH::JobSystem& m_jobs;   // physics::context のスレッドプール(全体で共有)
        u32 m_collision_steps;
        bool m_warned_update_error = false;

        // PhysicsSystem が参照するので、それより先に宣言する(後に破棄される)
        broad_phase_layer_map m_broad_phase_map;
        object_vs_broad_phase_filter m_object_vs_broad_phase;
        object_pair_filter m_object_pairs;
        contact_collector m_contacts;
        JPH::TempAllocatorImplWithMallocFallback m_temp;   // 足りない分は malloc で確保する(遅くなるが止まらない)
        // ヒープに置く(JPH のベクトル型の 16 バイト境界を持ち込まない。MSVC の C4324 を避ける)
        std::unique_ptr<JPH::PhysicsSystem> m_system = std::make_unique<JPH::PhysicsSystem>();
    };
}
