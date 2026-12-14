#pragma once

// ファイルを丸ごと読む・書く(std::fstream。どのスレッドからでもよい)。
//
//   auto text = read_text_file( path );            // 失敗は「ファイルを開けません: <パス>」など
//   auto written = write_file_atomically( path, text );
//
// - read_binary_file() / read_text_file(): 中身をそのまま(文字は UTF-8 のまま。改行も変えない)
// - write_file_atomically(): 先祖のフォルダが無ければ作り、隣の一時ファイル(<名前>.saving)に書いてから置き換える
//   (途中で失敗しても前のファイルは残り、一時ファイルも消す)
// アセットの非同期の読み込みは platform::read_file()(テストで差し替える)を使う。

#include "ne/core/result.h"

#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne
{
    result<std::vector<std::byte>> read_binary_file( const std::filesystem::path& path );
    result<std::string> read_text_file( const std::filesystem::path& path );

    result<void> write_file_atomically( const std::filesystem::path& path, std::span<const std::byte> data );
    result<void> write_file_atomically( const std::filesystem::path& path, std::string_view text );
}
