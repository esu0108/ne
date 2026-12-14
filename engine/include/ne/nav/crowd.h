#pragma once

// 群衆: nav_agent を持つエンティティを NavMesh の上で目的地へ動かし、お互いを避けさせる。
//
//   registry.emplace<nav::nav_agent>( e );                     // components.h(シーンに保存する)
//   nav::set_destination( registry, e, target );
//   crowd.update( registry, mesh, frame.delta_time, &jobs );   // 毎フレーム(app::nav_module が game のステージで呼ぶ)
//   if( nav::status_of( registry, e ) == nav::agent_status::arrived ) { … }
//
// 1 回の update():
//   1. 経路: 目的地が変わったものに find_path(1 回に探す数は path_searches_per_update まで。溢れたものは待つ順に次へ)。
//      進んでいる間も replan_interval ごとに探し直す。NavMesh が替わったら(焼き直し・読み込み)全員を探し直す
//   2. 進みたい速度: 次の角へ。目的地の手前は止まれる速さに落とす
//   3. 回避(ORCA。XZ の平面): 近くのエージェント(格子で引く。neighbor_radius の中で近い順に max_neighbors まで)と
//      time_horizon 秒ぶつからない速度。譲る割合は優先度の比。エージェントごとに独立なのでジョブで並列に
//   4. 動かす: 加速度の範囲で速度を変え、NavMesh の上を滑らせて(壁で止まる)、高さは多角形から。transform に書く。
//      physics::character_controller を持つものは transform を動かさず、physics::character_input の速度にする
//      (坂・段差・ぶつかるのは物理。物理のステージは game のステージの後)
// - エージェントの半径と高さは NavMesh のエージェント(焼いたときの agent_type)。親を持たないエンティティであること
// - 着いたものも避ける相手になり、押されて離れたら目的地へ戻る
// - obstacles: 穴を開けていない動く障害物(円)。避ける相手で、譲らない
// - tiles_changed(): NavMesh のタイルを作り直した(障害物)。そのタイルにいる・そのタイルを通る経路を持つものを探し直す
// - off-mesh link: 経路が link の始点に着いたら on_link になり、終点へ渡る(跳ぶものは放物線、梯子は速さの半分。物理のキャラクターも
//   位置を直接動かす)。渡っている間は避けず、探し直さない(目的地を変えても渡り終えてから)
// - 状態(nav_agent_state)は保存しない

#include "ne/core/types.h"
#include "ne/nav/nav_query.h"

#include <entt/entity/fwd.hpp>

#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace ne::job
{
    class scheduler;
}

namespace ne::nav
{
    class nav_mesh;

    enum class agent_status : u8
    {
        idle,          // 目的地が無い
        waiting,       // 経路を探す順番を待っている
        moving,
        arrived,       // 着いた(目的地から stopping_distance の中)
        unreachable,   // 目的地に届く経路が無い(届く中で一番近い所で止まった)
        on_link,       // off-mesh link を渡っている(nav_agent_state::link が種類)
    };

    // 経路の角。link があれば、前の角からその種類の off-mesh link を渡って着く
    struct path_corner
    {
        glm::vec3 position = glm::vec3( 0.0f );
        std::optional<link_kind> link;
    };

    struct nav_agent_state
    {
        agent_status status = agent_status::idle;
        glm::vec3 destination = glm::vec3( 0.0f );
        glm::vec3 velocity = glm::vec3( 0.0f );   // 今の速度(m/s)
        std::vector<path_corner> path;            // 残りの経路の角(最後が目的地。届かなければ一番近い所)
        std::optional<link_kind> link;            // 渡っている off-mesh link の種類(on_link の間)
    };

    void set_destination( entt::registry& registry, entt::entity agent, const glm::vec3& destination );
    void stop( entt::registry& registry, entt::entity agent );   // エージェントの目的地を消して、その場で止まる
    agent_status status_of( const entt::registry& registry, entt::entity agent ) noexcept;

    struct crowd_desc
    {
        query_filter filter;                 // 通るエリアとコスト(全員で同じ)
        u32 path_searches_per_update = 32;
        float replan_interval = 2.0f;        // 動いている間に経路を探し直す間隔(秒)
        float neighbor_radius = 5.0f;        // 避ける相手を探す半径(メートル)
        u32 max_neighbors = 10;
        float time_horizon = 1.5f;           // 何秒先までぶつからないように避けるか(秒)
    };

    // 避ける円(穴を開けていない動く障害物)
    struct obstacle_disc
    {
        glm::vec3 position = glm::vec3( 0.0f );
        glm::vec3 velocity = glm::vec3( 0.0f );
        float radius = 0.5f;
    };

    struct crowd_statistics
    {
        u32 agents = 0;
        u32 path_searches = 0;   // 前の update() で経路を探した数
        u32 waiting = 0;         // 前の update() の後で、経路を探す順番を待っている数
        float milliseconds = 0.0f;
    };

    class crowd final
    {
    public:
        explicit crowd( const crowd_desc& desc = {} );
        ~crowd();
        crowd( crowd&& ) noexcept;
        crowd& operator=( crowd&& ) noexcept;

        // mesh が無ければ何もしない(読み込みを待つ)。delta_time が 0 なら経路だけ探す(止まっている)
        void update( entt::registry& registry, const nav_mesh* mesh, float delta_time, job::scheduler* jobs = nullptr,
                     std::span<const obstacle_disc> obstacles = {} );
        void tiles_changed( entt::registry& registry, std::span<const tile_coord> tiles );
        // 渡していた NavMesh が作り直された(同じアドレスでも中身は別)。次の update() で経路と探索を作り直す
        void mesh_replaced() noexcept;
        const crowd_statistics& statistics() const noexcept;

    private:
        struct impl;
        std::unique_ptr<impl> m_impl;
    };
}
