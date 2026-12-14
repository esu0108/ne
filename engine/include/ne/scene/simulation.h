#pragma once

// シミュレーションの時間(固定タイムステップ)。
//
// 物理やゲームロジックは固定の長さのステップ(既定 60 Hz)で進め、描画は前後2つのステップの状態を補間して描く
// (描画のフレームレートが何であっても、シミュレーションの結果が同じになり、動きも滑らかになる)。
//
//   const scene::simulation_frame frame = simulation.advance( real_delta );
//   for( u32 i = 0; i < frame.steps; ++i ) { ... frame.step 秒だけ進める ... }
//   ... 前のステップと現在のステップの状態を frame.alpha で補間して描く ...
//
// シーンごとに1つ持つ(シーンごとに一時停止できる)。ゲームスレッドだけが使う。
// 時刻は double で持つ(float では長時間動かすと精度が足りなくなる)。

#include "ne/core/types.h"

namespace ne::scene
{
    struct simulation_desc
    {
        double step = 1.0 / 60.0;        // 固定ステップの長さ(秒。初めの値は 60 Hz)
        u32 max_steps_per_frame = 8;     // 1 フレームに進めるステップ数の上限(処理落ちで遅れが増え続けるのを防ぐ。超えた分は捨てる)
    };

    // advance() の結果
    struct simulation_frame
    {
        u32 steps = 0;        // このフレームに進める固定ステップの数(0 のこともある)
        double step = 0.0;    // 固定ステップの長さ(秒)
        float alpha = 0.0f;   // 補間係数 [0, 1]: 前のステップの状態から現在のステップの状態へ、どれだけ進んだ位置を描くか
    };

    class simulation final
    {
    public:
        explicit simulation( const simulation_desc& desc = {} );

        // 実時間を real_delta 秒進め、このフレームに進めるステップの数と補間係数を返す。
        // 返したステップは、呼んだ側が必ず実行する(step_count() と time() はそのステップを含む)
        simulation_frame advance( double real_delta );
        // 最後の advance() が返したステップを実行しなかった(アプリがステージを止めた): その advance() が無かったことにする
        // (数えたステップ・積んだ時間・補間係数を戻す)。advance() の直後に、frame はその戻り値
        void skip( const simulation_frame& frame ) noexcept;

        // 一時停止。止めている間は実時間を積まず、補間係数もそのまま(画面が止まる)
        void set_paused( bool on ) noexcept { m_paused = on; }
        bool paused() const noexcept { return m_paused; }

        // 一時停止中に、次の advance() で1ステップだけ進める(コマ送り)。動いているときは何もしない
        void request_single_step() noexcept { m_single_step = m_paused; }

        // 時間の速さ(1 で実時間と同じ。0.5 でスロー)。0 以上
        void set_time_scale( double scale ) noexcept;
        double time_scale() const noexcept { return m_time_scale; }

        double step() const noexcept { return m_desc.step; }
        u64 step_count() const noexcept { return m_step_count; }

        // 最後のステップを終えた時刻(秒)= step_count() * step()
        double time() const noexcept { return static_cast<double>( m_step_count ) * m_desc.step; }

        // 描く時刻(秒): 前のステップと最後のステップの間を補間係数で補間した時刻(最後のステップより最大1ステップ遅れる)
        double render_time() const noexcept;

    private:
        simulation_desc m_desc;
        double m_accumulator = 0.0;   // まだステップにしていない時間(秒。step 未満)
        double m_time_scale = 1.0;
        u64 m_step_count = 0;
        float m_alpha = 0.0f;
        double m_previous_accumulator = 0.0;   // 最後の advance() の前(skip() で戻す)
        float m_previous_alpha = 0.0f;
        bool m_paused = false;
        bool m_single_step = false;
    };
}
