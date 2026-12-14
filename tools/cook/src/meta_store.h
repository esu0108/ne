#pragma once

// ne_cook がメタファイル(ne/asset/meta_file.h)を読む・無ければ作る

#include "ne/asset/meta_file.h"
#include "ne/core/result.h"

#include <filesystem>
#include <span>
#include <string_view>
#include <utility>

namespace ne::cook
{
    // メタファイルを読み込む。無ければ新しい GUID で作成する(モデルの前の種類の名前 mesh は model に書き直す)。
    // defaults にあるキーが足りなければ追加して保存し直す。
    result<asset::meta_file> load_or_create_meta( const std::filesystem::path& source, std::string_view type,
                                           std::span<const std::pair<std::string_view, std::string_view>> defaults );
}
