#pragma once

// プロセス全体の初期化と、ウィンドウメッセージの処理(Win32)。メインスレッドから呼ぶ。

#include "ne/core/result.h"

#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::platform
{
    // プロセス全体の初期化。最初に一度だけ呼ぶ(Per-Monitor V2 の DPI 対応を有効にする)
    result<void> initialize();

    // ウィンドウメッセージを処理する。
    // wait が true なら、メッセージが来るまでスレッドを眠らせてから処理する。
    // WM_QUIT を受け取ったら false を返す。
    bool pump_messages( bool wait );

    // メッセージが来るか、handles(Win32 の HANDLE。スレッドなど)のどれかがシグナル状態になるまで眠る。
    // シグナル状態になったハンドルの番号を返す。メッセージが来たときは -1(pump_messages( false ) で処理する)
    int wait_for_messages_or( std::span<void* const> handles );

    // プロセスを終える(WM_QUIT を送る。メッセージの処理が終わる)
    void request_quit( int exit_code = 0 );

    // 実行ファイルがあるフォルダ
    std::filesystem::path executable_directory();

    // ファイルの中身をすべて読み込む
    result<std::vector<std::byte>> read_file( const std::filesystem::path& path );

    // ユーザーごとの ne のデータのフォルダ(Windows では %LOCALAPPDATA%\ne。無ければ作らない。分からなければ空)
    std::filesystem::path user_data_directory();

    // OS の UI の言語(BCP 47。"ja-JP" など)。分からなければ "en"
    std::string ui_language();

    // 続けられない誤りを人に見せる(Windows ではメッセージボックス。閉じるまで呼んだスレッドを止める)。
    // コンソールの無い実行ファイルでも分かるように、app::run() が起動に失敗したときと、実行中の誤りで止まったときに使う
    void show_error( std::string_view title, std::string_view body );
}
