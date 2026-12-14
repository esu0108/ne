#pragma once

// エディタの中で変換した結果(asset_cooker::poll())。変換できなかったものは document_manager::assets_cook_failed() で各タブへ配る

#include "ne/asset/asset_database.h"
#include "ne/core/guid.h"

#include <string>
#include <vector>

namespace ne::editor
{
    struct cook_failure
    {
        std::string source;   // 元ファイル(元のアセットのフォルダからのパス。'/' で区切る)
        guid id;              // 元ファイルのメタファイルの GUID(読めなければ無効。変換できたものの asset_entry::id と同じ)
        std::string message;  // 理由
    };

    struct cook_results
    {
        std::vector<asset::asset_entry> cooked;   // 変換できたもの
        std::vector<cook_failure> failed;         // 変換できなかったもの
    };
}
