#pragma once

// 変換できる元ファイルの拡張子と、そのアセットの種類(ne_cook の cook_asset() の振り分け、エディタが作る・取り込むときのメタファイル)。
// 拡張子の一覧は cmake/ne_assets.cmake の ne_asset_extensions() とテストで比べる。種類の名前は各部の定数
// (render::gpu_mesh::asset_type など。ne_core からは読めないので文字で持つ)ともテストで比べる。

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace ne::asset
{
    struct source_type
    {
        std::string_view extension;   // 拡張子(小文字。".gltf" など)
        std::string_view type;        // メタファイルの種類("model")。変換したインデックスの種類と違うことがある(モデルは mesh)
    };

    // 全部(拡張子の重なりは無い)。モデル、音、フォント、環境、テクスチャ(画像。.gltf が使う画像は変換で飛ばす)、UI、スタイルシート、シーン、ライトプローブ、レンダーパイプライン、入力の割り当て、マテリアル
    std::span<const source_type> source_types() noexcept;

    // 拡張子を ASCII の小文字で(".GLTF" → ".gltf"。".gltf" だけの名前・フォルダの区切りで終わる名前は拡張子なし)
    std::string lower_extension( const std::filesystem::path& path );
    // path(元ファイル)のアセットの種類(変換できない拡張子なら無し)
    std::optional<std::string_view> source_type_of( const std::filesystem::path& path );
    // 変換できる元ファイル
    bool is_source_file( const std::filesystem::path& path );
}
