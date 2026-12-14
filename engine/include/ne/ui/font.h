#pragma once

// フォントのアセット(.nfont を読み込んだもの)と、そのストレージ。
//
// 中身は元のフォントのファイルと、それを開いた HarfBuzz のフォント(src/ui/harfbuzz.h)。
// 読み込み(load)はワーカーで行い、読み終わったフォントはどのスレッドから読んでもよい(書き換えない)。
// 字の並べ方と輪郭のデータ作りは ui::text_system(ne/ui/text.h)が行う。

#include "ne/asset/asset.h"
#include "ne/asset/file_assets.h"
#include "ne/core/guid.h"
#include "ne/core/result.h"
#include "ne/core/types.h"

#include <cstddef>
#include <memory>
#include <string_view>
#include <vector>

namespace ne::ui
{
    // 字の高さの情報(フォントの単位。1 em = units_per_em)。y は上が正
    struct font_metrics
    {
        u32 units_per_em = 1000;
        float ascender = 0.0f;    // ベースラインから上端まで(正。フォントの単位)
        float descender = 0.0f;   // ベースラインから下端まで(負。フォントの単位)
        float line_gap = 0.0f;    // 行の間に足す量(フォントの単位)
        float underline_offset = 0.0f;      // ベースラインから下線の上端まで(下が負。フォントに無ければ -0.1em)
        float underline_thickness = 0.0f;   // 下線の太さ(フォントの単位。フォントに無ければ 0.05em)
        float strikeout_offset = 0.0f;      // ベースラインから取り消し線の上端まで(フォントに無ければ 0.3em)
        float strikeout_thickness = 0.0f;   // 取り消し線の太さ(フォントの単位。フォントに無ければ下線と同じ)
    };

    // 太さの範囲(wght 軸。100〜900 の値)。軸の無いフォントは min = base = max(太くするときは合成の太字)
    struct font_weight_range
    {
        float min = 400.0f;
        float base = 400.0f;   // 読み込んだときの太さ(.nfont / font_file_options の weight。0 なら 400、軸の範囲に無ければ軸の既定)
        float max = 400.0f;
        bool variable = false; // 可変フォント(wght 軸がある)
    };

    // font::from_font_file() の設定
    struct font_file_options
    {
        u32 face_index = 0;   // TTC(複数のフォントをまとめたファイル)のうち使うものの番号
        float weight = 0.0f;  // 可変フォントの太さ(wght 軸)。0 なら 400(CSS の normal。軸の範囲に無ければ軸の既定)
        guid id;              // 空なら新しく作る(字のキャッシュはフォントの id で引くので、別のフォントに同じ id を付けない)
    };

    class font
    {
    public:
        // 一覧(asset_manifest.txt)でのアセットの種類の名前(asset::file_assets が種類の確認に使う)
        static constexpr std::string_view asset_type = "font";
        static constexpr std::string_view label = "フォント";
        static result<font> load( std::vector<std::byte> file, const guid& font_id );   // 変換済みのファイル(.nfont)を検証して読む

        // 元のフォントのファイル(TTF / OTF / TTC)から直接作る(テストとツール用)
        static result<font> from_font_file( std::vector<std::byte> font_file, const font_file_options& options = {} );

        font( font&& ) noexcept;
        font& operator=( font&& ) noexcept;
        ~font();

        const guid& id() const noexcept { return m_id; }
        const font_metrics& metrics() const noexcept { return m_metrics; }
        const font_weight_range& weight_range() const noexcept { return m_weights; }
        u32 glyph_count() const noexcept;
        bool has_glyph( char32_t codepoint ) const noexcept;   // その文字の字形を持つ(フォールバックの判定)

        struct impl;
        const impl& internal() const noexcept { return *m_impl; }

    private:
        font( std::unique_ptr<impl> state, const guid& font_id );

        std::unique_ptr<impl> m_impl;
        guid m_id;
        font_metrics m_metrics;
        font_weight_range m_weights;
    };

    using font_asset = asset::asset<font>;

    // フォントのアセットのストレージ(非同期の読み込み。asset/file_assets.h)
    using font_assets = asset::file_assets<font>;
}
