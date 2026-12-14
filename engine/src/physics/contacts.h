#pragma once

// 接触の受け取り(physics_world が Jolt に渡す ContactListener)。engine/src/physics の中だけで読む

#include "ne/physics/collision.h"

#include "jolt.h"

#include <mutex>
#include <unordered_map>
#include <vector>

namespace ne::physics::detail
{
    // Jolt のワーカーから同時に呼ばれるので、ロックで守る。
    // サブ形状の組ごとの接触を、物体の組ごとに数えて begin / end にまとめる。
    //
    // Jolt は物体が眠ると、その物体の接触をすべて「離れた」として知らせる(起きると改めて「触れた」と知らせる)。
    // ゲームから見ると触れたままなので、眠ったことによる「離れた」は保留にし(suspended)、起きた後のステップで
    // 改めて触れたら保留を解き、触れなかったら本当に離れたものとして扱う
    class contact_collector final : public JPH::ContactListener
    {
    public:
        void OnContactAdded( const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold,
                             JPH::ContactSettings& settings ) override;
        void OnContactRemoved( const JPH::SubShapeIDPair& key ) override;

        // ステップの後(ワーカーが止まっている)に呼ぶ: そのステップのイベントを順を決めて out の後ろに足す
        void flush( const JPH::BodyInterface& bodies, std::vector<contact_event>& out );

    private:
        struct sub_contact
        {
            JPH::uint64 pair = 0;
            bool suspended = false;
        };

        struct sub_pair_hash
        {
            std::size_t operator()( const JPH::SubShapeIDPair& p ) const noexcept { return static_cast<std::size_t>( p.GetHash() ); }
        };

        using sub_map = std::unordered_map<JPH::SubShapeIDPair, sub_contact, sub_pair_hash>;

        static JPH::uint64 body_pair( JPH::BodyID a, JPH::BodyID b )
        {
            return ( static_cast<JPH::uint64>( a.GetIndexAndSequenceNumber() ) << 32 ) | b.GetIndexAndSequenceNumber();
        }

        void remove( sub_map::iterator sub );

        struct touching
        {
            u32 count = 0;
            entt::entity a = entt::null;
            entt::entity b = entt::null;
        };

        std::mutex m_mutex;
        sub_map m_sub_pairs;
        std::unordered_map<JPH::uint64, touching> m_pairs;
        std::vector<JPH::SubShapeIDPair> m_removed;
        std::vector<JPH::SubShapeIDPair> m_suspended;
        std::vector<contact_event> m_events;
    };
}
