#pragma once

// 物理の全体の状態(Jolt の初期化と、計算に使うスレッド)。プロセスに1つだけ作り、すべての physics_world が共有する。
//
//   auto physics = physics::context::create().value();
//   auto world = physics::physics_world::create( *physics, scene ).value();
//
// スレッドは Jolt 付属のスレッドプール(JPH::JobSystemThreadPool)。計算していない間は眠っている。
// ne::job(enkiTS)の上で動かすと、2000 個の物体が動き続けるシーンで 1 ステップの計算が 25〜35% 遅く、
// コードも複雑になるため、物理だけは専用のスレッドを使う。
//
// メッシュコライダー(physics::mesh_shape)の形も、ここで GUID ごとに1回だけ作って共有する。
// 変換済みの .nmesh(描画と同じアセット)から、頂点の位置とインデックスを読んで Jolt の MeshShape を作る。
// 読み込みと形の作成はスレッドプールで非同期に行い、終わるまで物体は作られない(physics_world が待つ)。
// 作った形は context を破棄するまで残る。
//
// すべての physics_world より後に破棄する。

#include "ne/asset/asset_database.h"
#include "ne/core/result.h"
#include "ne/core/types.h"

#include <memory>

namespace ne::job
{
    class scheduler;
}

namespace ne::physics
{
    struct context_desc
    {
        u32 worker_threads = 0;   // 計算に使うスレッドの数。0 なら論理コア数 - 2(ゲームスレッドと描画スレッドの分を空ける。最低 1)
        // メッシュコライダー: GUID からファイルを探す一覧と、読み込みに使うジョブシステム(どちらかが無ければメッシュコライダーは使えない)。
        // どちらも context より長く生かす
        const asset::asset_database* assets = nullptr;
        job::scheduler* jobs = nullptr;
    };

    class context final : non_copyable
    {
    public:
        static result<std::unique_ptr<context>> create( const context_desc& desc = {} );
        ~context();

        u32 worker_threads() const;

        struct impl;   // 中身は engine/src/physics だけが知る(physics_world の実装がメッシュの形を問い合わせる)

    private:
        context();
        friend class physics_world;
        std::unique_ptr<impl> m_impl;
    };
}
