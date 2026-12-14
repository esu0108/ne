#pragma once

// シーンのナビゲーションをまとめて毎フレーム進める(app::nav_module が持ち、game のステージで update() を呼ぶ):
//
//   nav::nav_world world;
//   world.update( registry, frame.delta_time, &jobs );   // 焼いた NavMesh(nav_mesh_settings::baked)で
//   nav::nav_query query( *world.mesh() );               // 障害物の穴を含む今の NavMesh
//
// 1. NavMesh: 焼いたもの(読み終わったもの)を使う。dynamic_obstacles ならコピーを作り(穴を開けるので)、それを使う。
//    焼いたものが替われば作り直す(穴は開け直す)
// 2. 障害物(nav_obstacle): 置いた所から動かない(位置 obstacle_move_tolerance・向き 3° の中)まま carve_delay 秒たてば穴を開け、
//    動けば穴を戻す。外したもの・消したものの穴も戻す。触れたタイルは 1 回に obstacle_tiles_per_update 枚ずつ作り直し、
//    終われば群衆に知らせる(crowd::tiles_changed())。穴を開けていないもの(動いている・carve が false・NavMesh が dynamic でない)は、
//    群衆が避ける円(obstacle_disc。ボックスは XZ の外接円)
// 3. 群衆(crowd)を進める
// シーンを空にしたら clear() で状態を消す(焼いた NavMesh の参照・コピーと穴・障害物の記録・群衆の経路と探索。app::nav_module の
// clear_scene())。消さないと、捨てた NavMesh のアドレスに次のシーンの NavMesh が来たとき、前のコピーを使い続ける

#include "ne/nav/crowd.h"
#include "ne/nav/nav_mesh.h"

#include <entt/entity/fwd.hpp>

#include <memory>

namespace ne::job
{
    class scheduler;
}

namespace ne::nav
{
    struct nav_world_desc
    {
        crowd_desc crowd;
        u32 obstacle_tiles_per_update = 4;
        float obstacle_move_tolerance = 0.05f;   // 障害物が止まっているとみなす、位置のずれの上限(メートル)
    };

    class nav_world final
    {
    public:
        explicit nav_world( const nav_world_desc& desc = {} );
        ~nav_world();
        nav_world( nav_world&& ) noexcept;
        nav_world& operator=( nav_world&& ) noexcept;

        void update( entt::registry& registry, float delta_time, job::scheduler* jobs = nullptr );   // baked_nav_mesh( registry ) で
        void update( entt::registry& registry, const nav_mesh* baked, float delta_time, job::scheduler* jobs = nullptr );

        // 状態を全部消し、作ったときと同じにする(crowd() の参照はそのまま使える)。設定(nav_world_desc)は残す
        void clear();

        const nav_mesh* mesh() const noexcept;   // 今使っている NavMesh(障害物の穴を含む。無ければ nullptr)
        nav::crowd& crowd() noexcept;
        u32 carved_obstacles() const noexcept;   // 穴を開けている障害物の数
        bool obstacles_up_to_date() const noexcept;   // 穴の変化をすべてタイルに反映した

    private:
        struct impl;
        std::unique_ptr<impl> m_impl;
    };
}
