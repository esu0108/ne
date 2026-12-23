#pragma once

// ne のファイルの拡張子(どれも .n で始まる小文字)。拡張子を書く所はここの定数を使う。
// 変換できる元ファイルの拡張子と種類の表は ne/asset/source_types.h。

#include <string_view>

namespace ne::asset::extensions
{
    // 元ファイル(assets/ に置き、ne_cook が変換する。テキストのものは変換しても同じ拡張子)
    inline constexpr std::string_view meta = ".nmeta";               // メタファイル(<元ファイル>.nmeta)
    inline constexpr std::string_view scene = ".nscene";             // シーン・プレハブ
    inline constexpr std::string_view ddgi = ".nddgi";               // DDGI(エディタが焼く)
    inline constexpr std::string_view lightmaps = ".nlmap";          // ライトマップ(エディタがベイクする)
    inline constexpr std::string_view irradiance_volume = ".nirvol"; // 照度のボリューム(エディタがライトマップと一緒にベイクする)
    inline constexpr std::string_view navmesh = ".nnav";             // NavMesh(エディタが焼く)
    inline constexpr std::string_view ui = ".nui";                   // UI の要素の木
    inline constexpr std::string_view style = ".nss";                // UI のスタイルシート
    inline constexpr std::string_view render_pipeline = ".nrp";      // レンダーパイプライン
    inline constexpr std::string_view runtime_settings = ".nrs";     // ランタイム設定
    inline constexpr std::string_view input = ".ninput";             // 入力の割り当て
    inline constexpr std::string_view material = ".nmat";            // マテリアル
    inline constexpr std::string_view strings = ".ntxt";             // UI の文字の表(ローカライズ)

    // 変換済みのファイル(ne_cook が書き出す)
    inline constexpr std::string_view mesh = ".nmesh";
    inline constexpr std::string_view skeleton = ".nskel";
    inline constexpr std::string_view animation = ".nanim";
    inline constexpr std::string_view sound = ".nsound";
    inline constexpr std::string_view font = ".nfont";
    inline constexpr std::string_view texture = ".ntex";
    inline constexpr std::string_view environment = ".nibl";            // 環境光
    inline constexpr std::string_view ddgi_brick = ".nddgibrick";       // DDGI のブリック
}
