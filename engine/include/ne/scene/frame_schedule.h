#pragma once

// 1 フレームのステージ(ゲームスレッド)。順はエンジンが決め、各ステージに関数(システム)を登録する。
//
//   ステージ        すること                                                   主な登録
//   game            入力とゲームのロジック。world に渡すものを決める           (app::application::update() が最初)
//   animation       トランスフォームとブレンドシェイプの重みを作る                         anim::register_systems()
//   simulation      固定ステップで進め、結果を transform に書き戻す            physics::register_systems()
//   secondary_animation  物理で動いた体に合わせて揺れものを揺らし、ジョイントアタッチメントをジョイントに合わせる   anim::register_systems()
//   late_game       world の結果を使う(カメラを追わせる、接触で音を鳴らす)   (app::application::late_update() が最初)
//   audio           音源とリスナーをボイスに反映する                                 audio::register_systems()
//
// 最後のステージの後で、app::run() がシーンの差分を取り出す(scene::extract_changes() など)。
// 同じステージの中は登録した順に呼ぶ。登録した関数が参照するもの(world など)は、clear() するまで生かしておく。
// app::run() はアプリを壊す前に clear() する。

#include "ne/core/types.h"
#include "ne/scene/simulation.h"

#include <array>
#include <cstddef>
#include <functional>
#include <vector>

namespace ne::scene
{
    enum class frame_stage : u8
    {
        game,
        animation,
        simulation,
        secondary_animation,
        late_game,
        audio,
    };

    inline constexpr std::size_t frame_stage_count = 6;

    // 登録した関数に渡すもの
    struct frame_info
    {
        u64 number = 0;            // フレームの番号(0 から)
        float time = 0.0f;         // 起動してからの時間(秒)
        float delta_time = 0.0f;   // 前のフレームからの時間(秒)
        simulation_frame simulation;   // このフレームに進める固定ステップ(scene::simulation::advance() の結果)
    };

    class frame_schedule final : non_copyable
    {
    public:
        using system = std::function<void( const frame_info& )>;

        frame_schedule() = default;

        void add( frame_stage stage, system fn );
        void run( frame_stage stage, const frame_info& frame ) const;
        void clear() noexcept;

        std::size_t size( frame_stage stage ) const noexcept { return m_systems[ static_cast<std::size_t>( stage ) ].size(); }

    private:
        std::array<std::vector<system>, frame_stage_count> m_systems;
    };
}
