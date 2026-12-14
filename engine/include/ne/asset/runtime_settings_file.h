#pragma once

// ランタイム設定のファイル(元のアセットのフォルダのルートの runtime.nrs。プロジェクトに 1 つ)。ゲームが起動するときに読む値で
// (ne/app/runtime_settings.h)、エディタのパイプラインのワークスペースの「ゲームで使う」が書く。ne_cook が種類 runtime_settings として
// 書き方を確認、文字のままコピーする。
//
//     # ne runtime settings
//     pipeline = 3f2a9c0e5b7d4e1f8a6b2c3d4e5f6071   ← ゲームが描くレンダーパイプライン(.nrp)の GUID
//     input = 8d1e…                                  ← ゲームの入力の割り当て(.ninput)の GUID(app::game_input::create( rt ))
//
// 「キー = 値」の行(# から始まる行はコメント)。書いていないキーは既定(どれも無し)。知らないキー・読めない値はエラー(行の番号を添える)

#include "ne/core/guid.h"
#include "ne/core/result.h"

#include <string>
#include <string_view>

namespace ne::asset
{
    inline constexpr std::string_view runtime_settings_asset_type = "runtime_settings";
    inline constexpr std::string_view runtime_settings_file = "runtime.nrs";   // 元のアセットのフォルダからの名前(決め打ち)

    struct runtime_settings
    {
        guid pipeline;   // レンダーパイプライン(.nrp)の GUID(無効なら標準のもの)
        guid input;      // 入力の割り当て(.ninput)の GUID(無効なら無し)

        bool operator==( const runtime_settings& ) const = default;
    };

    result<runtime_settings> parse_runtime_settings( std::string_view text );
    // 全部のキーを書く(無効な GUID のキーは書かない)。parse_runtime_settings() で読むと同じ値
    std::string serialize_runtime_settings( const runtime_settings& settings );
}
