#pragma once

// エディタで新しいアセットの元ファイルを作る(アセットのパネルの右クリックの「新規作成」)。
//
//   auto made = create_new_asset( source_root, "ui", new_asset_kinds()[ 0 ] );   // assets/ui/new_ui.nui と new_ui.nss
//
// - 中身は小さな見本。メタファイル(.nmeta。GUID と種類)も一緒に書く(変換すると同じ GUID になる)
// - 名前は new_<種類>、あれば new_<種類>_2 …(UI は .nui と .nss の両方が空いている名前)
// - 作ったものは次のビルドで変換される(それまでゲームからは find_asset() で引けない。エディタのタブでは開ける)

#include "ne/asset/asset_database.h"
#include "ne/core/result.h"

#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

namespace ne::editor
{
    struct new_asset_kind
    {
        std::string_view id;          // "ui" "style" "input" "pipeline" "material"
        std::string_view label_key;   // text_catalog の名前
    };

    std::span<const new_asset_kind> new_asset_kinds() noexcept;

    // folder は元ファイルの置き場からの相対('/' で区切る。"" はルート)。作ったアセット(開くものが先頭)。
    // 失敗は asset_files と同じ形(code が asset_file_error: no_source_root・exists(空いている名前が無い)・io。message は対象の名前)
    result<std::vector<asset::asset_entry>> create_new_asset( const std::filesystem::path& source_root, std::string_view folder,
                                                              const new_asset_kind& kind );
}
