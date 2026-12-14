#pragma once

// ゲームのコードの中の、アセットの名前らしい文字列を探す(ne_cook の --check-references と、エディタが名前を変えた・動かしたときに使う)。
//
// アセットの名前らしい文字列: "…" の中身が、元ファイルの拡張子(ne/asset/source_types.h)で終わり、空白・エスケープを含まないもの
//   rt.find_asset( "models/cube.gltf" )、ui_screen::create( rt, "ui/main.nui" )、scene_file = "scenes/main.nscene" など
// 数えないもの: コメントの中、生の文字列(R"(…)")、文字のリテラル。実行時に組み立てる名前("models/" + name)は見つけられない。

#include "ne/core/types.h"

#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::asset
{
    struct asset_name_in_text
    {
        u32 line = 1;       // 行の番号(1 から)
        std::string name;   // 文字列の中身(アセットの名前。元ファイルの置き場からの相対)
    };

    struct asset_reference
    {
        std::filesystem::path file;   // 参照を書いたコードのファイル
        u32 line = 1;
        std::string name;
    };

    // C++ のコードのファイル(.cpp .cc .cxx .h .hpp .hh .inl)
    bool is_code_file( const std::filesystem::path& path );

    // folders の下のコードのファイル(ファイルの名前の順。無いフォルダは飛ばす)
    std::vector<std::filesystem::path> code_files( std::span<const std::filesystem::path> folders );

    // C++ の文字の中の、アセットの名前らしい文字列(現れた順)
    std::vector<asset_name_in_text> find_asset_names( std::string_view code );
    // folders の下のコード(.cpp .cc .cxx .h .hpp .hh .inl)すべてから(ファイルの名前の順)
    std::vector<asset_reference> find_asset_references( std::span<const std::filesystem::path> folders );
    // そのうち source_root の下にファイルが無いもの(ne_cook --check-references)
    std::vector<asset_reference> find_missing_asset_references( std::span<const std::filesystem::path> folders,
                                                                const std::filesystem::path& source_root );
}
