#pragma once

// シーンのアニメーション。シーンごとに1つ持ち、ゲームスレッドで描画のフレームごとに update() する。
//
// animator を持つエンティティごとに(ジョブシステムで並列に):
//   1. レイヤーの時間とフェードを進める
//   2. レイヤーごとにクリップをサンプルし、重みで混ぜる(移動と拡大は重み付きの平均、回転は向きをそろえた和を正規化)
//   3. 親から子へ行列を掛けてモデル空間の行列にし、スキンの行列を作る(anim::pose)
//
// pose の付け外しはゲームスレッドで update() の最初に行う(並列の部分はコンポーネントの中身だけを書く)。
// 揺れもの(spring_bone_world)とジョイントアタッチメント(place_joint_attachments())は、この後の secondary_animation のステージで動く。

#include "ne/anim/components.h"
#include "ne/core/types.h"

#include <entt/entity/fwd.hpp>

#include <memory>

namespace ne::scene
{
    class scene;
    class frame_schedule;
    struct morph_weights;
}
namespace ne::job
{
    class scheduler;
}

namespace ne::anim
{
    class spring_bone_world;

    struct animation_statistics
    {
        u32 animated = 0;          // 直前の update() でポーズを作ったエンティティの数
        double update_ms = 0.0;    // 直前の update() にかかった時間(ミリ秒)
    };

    class animation_world final : non_copyable
    {
    public:
        animation_world( scene::scene& world, job::scheduler& jobs );
        ~animation_world();

        // レイヤーの時間を進めてポーズとブレンドシェイプの重みを作る。結果を書く先として、スケルトンが読み終わった animator に pose を、
        // ブレンドシェイプのクリップを鳴らす animator に scene::morph_weights を付ける
        void update( float delta_time );

        const animation_statistics& statistics() const noexcept;

    private:
        // ジョイントアタッチメントは world と同じシーンで動かす(シーンのレジストリは impl が持つ)
        friend void register_systems( scene::frame_schedule& schedule, animation_world& world, spring_bone_world* springs );

        struct impl;
        std::unique_ptr<impl> m_impl;
    };

    // animation のステージに world.update()、secondary_animation のステージに springs->update()(あれば)→ place_joint_attachments() を
    // この順に登録する(world と springs は schedule.clear() まで生かしておく)
    void register_systems( scene::frame_schedule& schedule, animation_world& world, spring_bone_world* springs = nullptr );
}
