#pragma once
// window.cpp と window_title_bar.cpp で共有する Win32 の内部の定義(windows.h を読む翻訳単位だけで使う)

#include "ne/core/types.h"

#include <windows.h>

#include <cstdint>

namespace ne::platform::detail
{
    // ウィンドウのスレッドへ送る自前のメッセージ
    inline constexpr UINT message_set_title = WM_APP + 1;   // 他のスレッドからのタイトル変更
    inline constexpr UINT message_set_cursor = WM_APP + 2;  // 他のスレッドからのカーソルの形の変更
    inline constexpr UINT message_wake = WM_APP + 3;        // メインスレッドを起こすだけ
    inline constexpr UINT message_text_input = WM_APP + 4;  // 他のスレッドからの文字の入力(IME)の切り替え
    inline constexpr UINT message_cancel_composition = WM_APP + 5;   // 他のスレッドからの IME の変換中の文字列の取り消し
    inline constexpr UINT message_frame_change = WM_APP + 6;         // 他のスレッドからのタイトルバーの切り替え
    inline constexpr UINT message_fullscreen = WM_APP + 7;           // 他のスレッドからの全画面の切り替え

    // 処理しないメッセージを Windows の既定の処理に渡す
    inline std::intptr_t default_procedure( HWND hwnd, u32 message, std::uintptr_t wparam, std::intptr_t lparam )
    {
        return static_cast<std::intptr_t>( DefWindowProcW( hwnd, message, static_cast<WPARAM>( wparam ), static_cast<LPARAM>( lparam ) ) );
    }
}
