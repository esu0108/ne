#pragma once

// ゲームパッド(XInput)。
//
// XInput は状態を読み続ける(ポーリングする)しかないので、メッセージを待って眠るアプリ(エディタやツール)の
// 眠りを妨げないよう、読み取りをメッセージのループやフレームのループから切り離す:
// - 専用のスレッドが、有効にされていて、しかもゲームパッドがつながっているときだけ、待てるタイマーで一定の間隔ごとに読む。
//   それ以外(無効、つながっていない)は何もせず眠ったまま。
// - つながった・外れたは WM_DEVICECHANGE(window が知らせる)で知り、つながっている番号だけを読む
//   (つながっていない番号を読み続けると重い)。
// - 状態が変わったときだけ gamepad_accumulator に書き、set_wake_window() のウィンドウを起こす(window::wake())。
// - 振動は set_vibration()。時間を指定すると、読み取りのスレッドがその時間で止める。
//
// read() はゲームスレッドから、ほかの呼び出しはどのスレッドからでもよい。

#include "ne/core/result.h"
#include "ne/core/types.h"
#include "ne/platform/input.h"

#include <chrono>
#include <memory>

namespace ne::platform
{
    class window;

    struct gamepad_desc
    {
        bool enabled = true;                                  // ツールでは false にしておき、必要なときだけ有効にできる
        std::chrono::microseconds interval{ 4000 };           // ゲームパッドを読む間隔(つながっている間)
        float left_stick_deadzone = 7849.0f / 32767.0f;       // 左スティックの遊び(0〜1。初めの値は XInput の推奨値)
        float right_stick_deadzone = 8689.0f / 32767.0f;
        float trigger_threshold = 30.0f / 255.0f;
    };

    class gamepad_service final : non_copyable
    {
    public:
        static result<std::unique_ptr<gamepad_service>> create( const gamepad_desc& desc = {} );
        ~gamepad_service();

        // 前回の read() からの状態(押した・離したボタンは、その間のすべて)
        gamepad_states read();

        void set_enabled( bool on );
        bool enabled() const noexcept;
        void set_interval( std::chrono::microseconds interval );
        u32 connected_mask() const noexcept;   // つながっているゲームパッドの番号のビット(ビット i が立っていれば番号 i がつながっている)

        // 振動。low は左(低い周波数の重い)モーター、high は右(高い周波数の軽い)モーターの強さ(0〜1)。
        // duration が 0 なら stop_vibration() まで続ける
        void set_vibration( u32 index, float low, float high, std::chrono::milliseconds duration = {} );
        void stop_vibration( u32 index );

        // 状態が変わったときに起こすウィンドウ(nullptr で止める)。ウィンドウより先に nullptr にするか、このサービスを破棄する
        void set_wake_window( window* target );

        struct impl;

    private:
        explicit gamepad_service( std::unique_ptr<impl> state );
        std::unique_ptr<impl> m_impl;
    };
}
