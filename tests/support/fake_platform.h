#pragma once

// 偽の platform(テスト用)。ne/platform/platform.h を、Win32 を使わずに実装する。
//
// - read_file() は本物のファイルを読む。set_file_read_delay() で、読み込みに時間がかかる状態を作れる(並行処理のテスト)。
// - show_error() は文を覚えるだけ(take_shown_errors())。
// - メッセージの処理は何もしない。wait_for_messages_or() は、スレッドの終了を直接は待てないので、
//   allow_message_loop_to_end() が呼ばれるまで「メッセージが来た」と返し続け、呼ばれた後は待機の対象を1つずつ
//   「終わった」と返す(app::run_frame_pipeline() はその後でスレッドを join するので、実際の終了はそこで待つ)。
//   呼ばれた直後は、もう1回だけ「メッセージが来た」と返す(その間に閉じる要求を見て、停止を求められるように)。

#include <chrono>
#include <string>
#include <vector>

namespace ne::test
{
    // read_file() を、0〜max の時間だけ遅らせる(スレッドごとに乱数で決める)
    void set_file_read_delay( std::chrono::microseconds max );

    // app::run_frame_pipeline() のメインスレッドのループを終えてよい(停止を求めた後に呼ぶ)
    void allow_message_loop_to_end();
    void reset_message_loop();

    // platform::show_error() に渡した文(「題名: 本文」)を、渡した順に取り出す(取り出すと空になる)
    std::vector<std::string> take_shown_errors();
}
