#pragma once

// メタファイルのモデルの変換の設定と、モデルの元ファイルを調べること。ne_cook がメッシュ(.nmesh)を作るのと、
// エディタのモデルのタブ(変換の設定)が使う
//
//   optimize = true            重複頂点の統合、頂点キャッシュ・オーバードロー・頂点フェッチの最適化
//   lod_count = 4              LOD の数(1〜8。1 なら作らない)
//   lod_reduction = 0.5        LOD ごとに三角形の数をこの割合にする(0.05〜0.95)
//   lightmap_uv = none         ライトマップの UV: none(作らない)・auto(xatlas で展開)・source(元のファイルの 2 つ目の UV)。
//                              無ければ none。スキンのあるメッシュには作れない
//   lightmap_resolution = 256  ライトマップの UV を並べる解像度(32〜4096)

#include "ne/asset/meta_file.h"
#include "ne/core/result.h"
#include "ne/core/types.h"

#include <filesystem>
#include <optional>
#include <string_view>

namespace ne::cook
{
    // ライトマップの UV の作り方
    enum class lightmap_uv_mode
    {
        none,        // 作らない
        automatic,   // xatlas で展開する(メタファイルでは auto)
        source,      // 元のファイルの 2 つ目の UV をそのまま使う
    };

    struct mesh_settings
    {
        bool optimize = true;
        u32 lod_count = 4;
        float lod_reduction = 0.5f;
        lightmap_uv_mode lightmap_uv = lightmap_uv_mode::none;
        u32 lightmap_resolution = 256;

        friend bool operator==( const mesh_settings&, const mesh_settings& ) = default;
    };

    inline constexpr u32 min_lod_count = 1;
    inline constexpr u32 max_lod_count = 8;
    inline constexpr float min_lod_reduction = 0.05f;
    inline constexpr float max_lod_reduction = 0.95f;
    inline constexpr u32 min_lightmap_resolution = 32;
    inline constexpr u32 max_lightmap_resolution = 4096;

    // 範囲の外の数は範囲に収める。lightmap_uv の分からない値はエラー
    result<mesh_settings> read_mesh_settings( const asset::meta_file& meta );
    // 書く(ほかのキーは残す。as_needed なら、ライトマップのキーは作るときか書いてあったときだけ)
    void write_mesh_settings( asset::meta_file& meta, const mesh_settings& settings, asset::meta_keys keys = asset::meta_keys::as_needed );
    std::string_view lightmap_uv_text( lightmap_uv_mode mode ) noexcept;   // メタファイルに書く名前(none・auto・source)

    // モデルの元ファイル(glTF・FBX)の中身のうち、変換の設定を選ぶのに要るもの
    struct model_probe
    {
        bool second_uv = false;   // 2 つ目の UV がある(lightmap_uv = source にできる)
        bool skinned = false;     // スキンがある(ライトマップの UV は作れない)
    };

    // 元ファイルを読んで調べる(ファイルを全部読むので重い。ワーカーで呼ぶ)
    result<model_probe> probe_model( const std::filesystem::path& source );
}
