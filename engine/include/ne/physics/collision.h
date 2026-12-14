#pragma once

// 衝突のレイヤー、問い合わせ(レイキャストなど)の結果、接触のイベント。

#include "ne/core/types.h"

#include <entt/entity/entity.hpp>

#include <glm/glm.hpp>

#include <array>

namespace ne::physics
{
    // 衝突のレイヤー(collider::layer)。0〜max_layers-1。どのレイヤーどうしが当たるかは layer_table で決める。
    // 意味はゲームが決める(例: 0 = 既定、1 = プレイヤー、2 = 弾、3 = 当たり判定だけのもの)
    using layer = u8;
    inline constexpr u32 max_layers = 16;
    inline constexpr u32 all_layers = ( 1u << max_layers ) - 1u;

    // レイヤーどうしの当たり方の表(対称)。既定はすべてのレイヤーどうしが当たる。
    // 動かない物体(static)どうしは、表に関係なく判定しない
    class layer_table
    {
    public:
        constexpr layer_table() { m_masks.fill( static_cast<u16>( all_layers ) ); }

        constexpr void set_collides( layer a, layer b, bool on )
        {
            set_bit( a, b, on );
            set_bit( b, a, on );
        }

        constexpr bool collides( layer a, layer b ) const noexcept
        {
            return a < max_layers && b < max_layers && ( m_masks[ a ] >> b & 1u ) != 0;
        }

        constexpr u16 mask( layer a ) const noexcept { return a < max_layers ? m_masks[ a ] : u16( 0 ); }

    private:
        constexpr void set_bit( layer a, layer b, bool value )
        {
            if( a >= max_layers || b >= max_layers )
            {
                return;
            }
            const u16 bit = static_cast<u16>( 1u << b );
            m_masks[ a ] = static_cast<u16>( value ? ( m_masks[ a ] | bit ) : ( m_masks[ a ] & ~bit ) );
        }

        std::array<u16, max_layers> m_masks{};
    };

    inline constexpr u32 layer_bit( layer l ) { return 1u << l; }

    // 問い合わせの対象の絞り込み
    struct query_filter
    {
        u32 layers = all_layers;              // 対象のレイヤー(layer_bit() の論理和)
        entt::entity ignore = entt::null;     // 除くエンティティ(自分自身など)
    };

    // レイキャストの結果
    struct ray_hit
    {
        entt::entity entity = entt::null;
        glm::vec3 position = glm::vec3( 0.0f );   // 当たった点(ワールド空間)
        glm::vec3 normal = glm::vec3( 0.0f );     // 当たった面の法線(外向き、正規化済み)
        float distance = 0.0f;                    // 始点からの距離(メートル)
    };

    // 形を動かしたときの結果(physics_world::cast)
    struct shape_hit
    {
        entt::entity entity = entt::null;
        glm::vec3 position = glm::vec3( 0.0f );   // 当たった相手の表面の点(ワールド空間)
        glm::vec3 normal = glm::vec3( 0.0f );     // 相手の面の法線(動かした形の側を向く)
        float fraction = 0.0f;                    // 移動量のうち、当たるまでに進んだ割合(0〜1。0 は初めから重なっている)
    };

    // 接触のイベント。collider::report_contacts が立っている物体を含む組だけを報告する。
    // サブ形状(メッシュの三角形など)がいくつ触れていても、物体の組ごとに begin と end を1回ずつ出す。
    // end のときは、エンティティがもう破棄されていることがある(registry.valid() で確認する)
    enum class contact_event_type : u8
    {
        begin,   // 触れ始めた
        end,     // 離れた(どちらかの物体が消えたときも)
    };

    // センサー(collider::sensor)のイベント。ステップごとに形の中を調べ、入ったものと出たものを出す。
    // 中にあった物が消えたら、すぐ中から外し、exit を次の update() のイベントに入れる(other はもう破棄されている。
    // registry.valid() で確認する)。センサー自身が消えたときは出さない
    enum class sensor_event_type : u8
    {
        enter,   // 中に入った
        exit,    // 中から出た(collider が外れた・消えたときも)
    };

    struct sensor_event
    {
        sensor_event_type type = sensor_event_type::enter;
        entt::entity sensor = entt::null;
        entt::entity other = entt::null;
    };

    struct contact_event
    {
        contact_event_type type = contact_event_type::begin;
        entt::entity a = entt::null;
        entt::entity b = entt::null;
        glm::vec3 position = glm::vec3( 0.0f );   // begin のとき: 接触点(ワールド空間)
        glm::vec3 normal = glm::vec3( 0.0f );     // begin のとき: 接触の法線(a から b の向き)
        float approach_speed = 0.0f;              // begin のとき: 近づく速さ(m/s。音の大きさなどに使う)
    };
}
