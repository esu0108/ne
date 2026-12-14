#pragma once

// OS のファイルとフォルダを選ぶダイアログ(Windows の「開く」ダイアログ)、エクスプローラーで見せる。
// 選び終わるまで呼んだスレッドを止める(ゲームスレッドから呼ぶとその間フレームが進まない。ツール向け)。

#include <filesystem>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace ne::platform
{
    // フォルダを選ぶ。title は題名(UTF-8)、start は初めに開くフォルダ(空なら OS の決めた所)。キャンセルなら空
    std::optional<std::filesystem::path> choose_folder( std::string_view title, const std::filesystem::path& start = {} );

    // ファイルの種類の絞り込み(UTF-8)。patterns は ; で区切ったワイルドカード("*.png;*.jpg")
    struct file_filter
    {
        std::string_view name;
        std::string_view patterns;
    };

    // 開くファイルを 1 つ選ぶ。filters の最初のものを初めに選ぶ(空なら全部のファイル)。キャンセルなら空
    std::optional<std::filesystem::path> choose_file( std::string_view title, std::span<const file_filter> filters,
                                                      const std::filesystem::path& start = {} );
    // 開くファイルをいくつも選ぶ(Ctrl・Shift+クリック)。キャンセルなら空
    std::vector<std::filesystem::path> choose_files( std::string_view title, std::span<const file_filter> filters,
                                                     const std::filesystem::path& start = {} );

    // エクスプローラーで file のあるフォルダを開き、file を選ぶ(止めない)。file は相対・「/」混じりでもよい。開けなければ false(理由はログに)
    bool reveal_in_explorer( const std::filesystem::path& file );
}
