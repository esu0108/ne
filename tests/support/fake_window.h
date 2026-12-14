#pragma once

// 偽の platform::window(テスト用)。ne/platform/window.h を、Win32 を使わずに実装する。
//
// - create() は desc の大きさのウィンドウを作る(DPI は 96)。表示も IME もしない。
// - request_close() は閉じる要求を立て、メッセージのループを終えてよいことにする(fake_platform.h)。
// - テストは下の関数で、リサイズ・最小化・キーの入力を起こし、タイトルを読む。

#include "ne/core/types.h"
#include "ne/platform/window.h"

#include <optional>
#include <string>

namespace ne::test
{
    void resize_window( platform::window& window, u32 width, u32 height );   // 大きさを変え、リサイズのマークを立てる
    void set_window_minimized( platform::window& window, bool minimized );
    void set_key( platform::window& window, u8 virtual_key, bool down );
    // ポインタ(カーソルを動かし、左のボタンを押す・離す、ホイールを回す。位置はクライアント領域の物理ピクセル)
    struct pointer_action
    {
        glm::vec2 position = glm::vec2( 0.0f );
        bool press = false;
        bool release = false;
        float wheel = 0.0f;
    };
    void pointer( platform::window& window, const pointer_action& action );
    std::string window_title( platform::window& window );                    // 最後に set_title() した文字列
    // 最後に set_text_input() した値(無効なら無し)
    std::optional<platform::text_input_area> window_text_input( platform::window& window );
    int cancelled_compositions();   // cancel_composition() を呼んだ回数(すべてのウィンドウの合計)
}
