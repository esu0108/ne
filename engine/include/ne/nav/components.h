#pragma once

// NavMesh のコンポーネント(シーンのファイルに保存する)。
//
// - nav_mesh_settings: シーンに 1 つ。エージェント・作り方と、焼いた NavMesh(.nnav)。エディタの「NavMesh を焼く」が
//   シーンの物から作って baked に入れる。ゲームは baked を読んで nav_query で使う(app::nav_module が読む関数を登録する)
// - nav_modifier: ボックスの中のエリアを替える(transform のトランスフォーム。既定は通れなくする)。焼くときに使う
// - nav_agent: NavMesh の上を動くもの(nav::crowd が動かす。目的地は nav::set_destination()。crowd.h)
// - nav_link: off-mesh link(transform の位置から、終点のエンティティか end_offset へ。焼くときに NavMesh に入る)
// - nav_obstacle: 動く障害物(nav::nav_world。止まっていれば NavMesh に穴を開け、動いていればエージェントが避ける)

#include "ne/asset/asset.h"
#include "ne/nav/nav_mesh.h"
#include "ne/nav/nav_types.h"

#include <entt/entity/entity.hpp>
#include <entt/entity/fwd.hpp>

#include <variant>

namespace ne::scene
{
    class component_registry;
    struct transform;
}

namespace ne::nav
{
    struct nav_mesh_settings
    {
        agent_type agent;
        build_settings build;
        asset::asset<nav_mesh> baked;
    };

    struct nav_modifier
    {
        glm::vec3 half_extents = glm::vec3( 0.5f );
        area_id area = not_walkable;
    };

    struct nav_link
    {
        entt::entity end = entt::null;                             // 終点のエンティティ(無ければ end_offset。動かして置ける)
        glm::vec3 end_offset = glm::vec3( 0.0f, 0.0f, 2.0f );      // リンクの終点(このエンティティのローカル。end のエンティティが無いときに使う)
        float radius = 0.5f;                                       // リンクの端を、この半径の中の NavMesh につなぐ(m)
        bool bidirectional = true;
        area_id area = ground;
        link_kind kind = link_kind::jump;
    };

    struct nav_agent
    {
        float speed = 3.5f;               // 最高の速さ(m/s)
        float acceleration = 8.0f;        // 加速度(m/s²)
        float stopping_distance = 0.2f;   // 目的地からこの距離に入ったら止まる(m)
        float priority = 1.0f;            // 回避の優先度(大きいほど譲らない。0 より大きく)
        bool face_movement = true;        // 進む向きへ回す(ローカルの +Z を前とする)
    };

    // 障害物の形(ローカル。transform の拡大を掛ける)
    struct obstacle_box_shape
    {
        glm::vec3 half_extents = glm::vec3( 0.5f );   // ボックスの半分の大きさ(m。transform の位置が中心)
    };
    struct obstacle_cylinder_shape
    {
        float radius = 0.5f;   // 円柱の半径(m。transform の位置が底)
        float height = 1.0f;
    };

    struct nav_obstacle
    {
        std::variant<obstacle_box_shape, obstacle_cylinder_shape> shape = obstacle_box_shape{};
        bool carve = true;                            // 止まっていれば穴を開ける(焼いた NavMesh が dynamic_obstacles のとき)
        float carve_delay = 0.5f;                     // 止まってから穴を開けるまでの時間(秒)
    };

    // nav_mesh_settings・nav_modifier・nav_link・nav_agent・nav_obstacle(と agent_type・build_settings・形と link の種類の型)。NavMesh を読む関数は所有者が登録する
    // (components.types().asset_loader<nav_mesh>())
    void register_components( scene::component_registry& components );

    // 障害物のワールドの形(pose は world_pose。拡大を掛ける。ボックスは Y 軸の回りの向きだけを使う)
    obstacle_shape world_obstacle_shape( const nav_obstacle& obstacle, const scene::transform& pose );

    // シーンの nav_mesh_settings の焼いた NavMesh(読み終わっていなければ、無ければ nullptr)
    const nav_mesh* baked_nav_mesh( const entt::registry& registry );
}
