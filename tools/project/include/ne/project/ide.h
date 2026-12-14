#pragma once

// プロジェクトのフォルダを IDE で開く(Windows だけ)。起動したらすぐ返す(待たない)。
//
// - Visual Studio: vswhere で C++ のツールのある最新の Visual Studio の devenv.exe を探し、フォルダとして開く
//   (CMakePresets.json を読んで構成し、そのままビルド・デバッグできる)
// - VS Code: PATH の code(bin\code.cmd)の 1 つ上の Code.exe、無ければ既定の置き場(使う人ごと・全員)の Code.exe。
//   CMakePresets.json は CMake Tools の拡張機能が読む

#include "ne/core/result.h"
#include "ne/core/types.h"
#include "ne/project/messages.h"
#include "ne/project/project.h"

#include <filesystem>
#include <string>
#include <string_view>

namespace ne::project
{
    enum class ide : u8
    {
        visual_studio,
        vscode,
    };
    std::string_view ide_name( ide which ) noexcept;   // IDE の表示の名前(Visual Studio / VS Code)

    // 引数を 1 つ引用符で囲む(CommandLineToArgvW の決まり: 中の " は \"、引用符の直前に来る \ は 2 つにする。"C:\" が閉じなくならないように)
    std::wstring quote_argument( std::wstring_view argument );
    // 起動する 1 行: "<実行ファイル>" "<フォルダ>"
    std::wstring ide_command_line( const std::filesystem::path& executable, const std::filesystem::path& folder );

    // IDE の実行ファイル(見つからなければ、入れ方か設定で変えるよう添えたエラー)
    result<std::filesystem::path> find_ide( ide which, const messages& texts = {} );
    // プロジェクトのフォルダを which の IDE で開く
    result<void> open_in_ide( const project_info& info, ide which, const messages& texts );
}
