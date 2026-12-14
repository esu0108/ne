#pragma once

// 衝突のレイヤー(Jolt のレイヤーと広域判定のレイヤーへの対応)と、物体のユーザーデータ。engine/src/physics の中だけで読む

#include "ne/physics/collision.h"

#include "jolt.h"

#include <entt/entity/entity.hpp>

namespace ne::physics::detail
{
    inline entt::entity entity_of( JPH::uint64 user_data ) { return static_cast<entt::entity>( static_cast<u32>( user_data ) ); }

    // --- 衝突のレイヤー ---
    // Jolt の ObjectLayer = ( レイヤー << 1 ) | 動くか。広域判定のレイヤーは「動かない / 動く」の2つ(動かない物体どうしは判定しない)
    constexpr JPH::ObjectLayer object_layer( layer l, bool moving )
    {
        return static_cast<JPH::ObjectLayer>( ( static_cast<u32>( l ) << 1 ) | ( moving ? 1u : 0u ) );
    }
    constexpr layer user_layer( JPH::ObjectLayer l ) { return static_cast<layer>( l >> 1 ); }
    constexpr bool is_moving( JPH::ObjectLayer l ) { return ( l & 1u ) != 0; }

    namespace broad_phase_layers
    {
        constexpr JPH::BroadPhaseLayer non_moving( 0 );
        constexpr JPH::BroadPhaseLayer moving( 1 );
        constexpr JPH::uint count = 2;
    }

    class broad_phase_layer_map final : public JPH::BroadPhaseLayerInterface
    {
    public:
        JPH::uint GetNumBroadPhaseLayers() const override { return broad_phase_layers::count; }

        JPH::BroadPhaseLayer GetBroadPhaseLayer( JPH::ObjectLayer object ) const override
        {
            return is_moving( object ) ? broad_phase_layers::moving : broad_phase_layers::non_moving;
        }

#if defined( JPH_EXTERNAL_PROFILE ) || defined( JPH_PROFILE_ENABLED )
        const char* GetBroadPhaseLayerName( JPH::BroadPhaseLayer broad_phase ) const override
        {
            return broad_phase == broad_phase_layers::non_moving ? "non_moving" : "moving";
        }
#endif
    };

    // 物体のレイヤーと広域判定のレイヤー: 動かない物体は「動く」レイヤーの木だけを調べればよい
    class object_vs_broad_phase_filter final : public JPH::ObjectVsBroadPhaseLayerFilter
    {
    public:
        bool ShouldCollide( JPH::ObjectLayer object, JPH::BroadPhaseLayer broad_phase ) const override
        {
            return is_moving( object ) || broad_phase == broad_phase_layers::moving;
        }
    };

    class object_pair_filter final : public JPH::ObjectLayerPairFilter
    {
    public:
        explicit object_pair_filter( const layer_table& layers ) : m_table( layers ) {}

        bool ShouldCollide( JPH::ObjectLayer a, JPH::ObjectLayer b ) const override
        {
            return ( is_moving( a ) || is_moving( b ) ) && m_table.collides( user_layer( a ), user_layer( b ) );
        }

        const layer_table& table() const noexcept { return m_table; }

    private:
        layer_table m_table;
    };

    // 広域判定の「動く」レイヤーの木だけを調べる(dynamic・kinematic・キャラクター。static を初めから候補に入れない)
    class moving_broad_phase_filter final : public JPH::BroadPhaseLayerFilter
    {
    public:
        bool ShouldCollide( JPH::BroadPhaseLayer layer ) const override { return layer == broad_phase_layers::moving; }
    };

    // 問い合わせの絞り込み(レイヤーの論理和と、除く物体)
    class query_layer_filter final : public JPH::ObjectLayerFilter
    {
    public:
        explicit query_layer_filter( u32 layers ) : m_layers( layers ) {}
        bool ShouldCollide( JPH::ObjectLayer object ) const override { return ( m_layers >> user_layer( object ) & 1u ) != 0; }

    private:
        u32 m_layers;
    };

    class query_body_filter final : public JPH::BodyFilter
    {
    public:
        explicit query_body_filter( JPH::BodyID ignore ) : m_ignore( ignore ) {}
        bool ShouldCollide( const JPH::BodyID& id ) const override { return id != m_ignore; }

    private:
        JPH::BodyID m_ignore;
    };

    // 物体のユーザーデータ: 下位 32 bit がエンティティ、32 bit 目が「接触を報告する」
    constexpr JPH::uint64 report_contacts_bit = JPH::uint64( 1 ) << 32;

    inline JPH::uint64 make_user_data( entt::entity e, bool report_contacts )
    {
        return static_cast<JPH::uint64>( entt::to_integral( e ) ) | ( report_contacts ? report_contacts_bit : 0 );
    }
}
