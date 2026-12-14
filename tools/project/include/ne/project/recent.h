#pragma once

// 最近開いたプロジェクト(ランチャーの一覧)。

#include "ne/core/result.h"

#include <cstddef>
#include <filesystem>
#include <span>
#include <vector>

namespace ne::project
{
    // 最近開いたプロジェクトのフォルダ(新しい順。同じものは 1 つ。最大 recent_limit 個)。ファイルは UTF-8 で 1 行に 1 つ
    inline constexpr std::size_t recent_limit = 10;
    std::vector<std::filesystem::path> load_recent( const std::filesystem::path& file );   // 最近開いたプロジェクトの一覧を読む(無いか読めなければ空)
    result<void> save_recent( const std::filesystem::path& file, std::span<const std::filesystem::path> folders );
    // folder を一覧の先頭にする(あれば前へ移す)
    std::vector<std::filesystem::path> add_recent( std::span<const std::filesystem::path> folders, const std::filesystem::path& folder );
}
