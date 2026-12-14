#pragma once

// 変換済みのフォントのファイル(.nfont)の形式。ne_cook が TrueType / OpenType のファイルから書き出し、エンジン(ne::ui)が読み込む。
// ファイルの構成はチャンク(ne/asset/chunk_file.h)。
//
// 元のフォントのファイルをそのまま持つ(字の並べ方と輪郭の取り出しは実行時に HarfBuzz が行う)。
// 字の輪郭は使う字だけを実行時に GPU 用のデータにする(ne/ui/text.h)ので、事前に焼いた画像は持たない。

#include "ne/asset/chunk_file.h"
#include "ne/core/types.h"

namespace ne::asset::font_format
{
    using chunk_file::make_fourcc;

    inline constexpr u32 magic = make_fourcc( 'N', 'E', 'F', 'T' );
    inline constexpr u32 version = 1;

    inline constexpr u32 chunk_info = make_fourcc( 'I', 'N', 'F', 'O' );   // INFO チャンクの id(中身は font_info が 1 つ)
    inline constexpr u32 chunk_data = make_fourcc( 'D', 'A', 'T', 'A' );   // DATA チャンクの id(中身は元のフォントのファイル。TTF / OTF / TTC)

    struct font_info
    {
        u32 face_index;   // TTC(複数のフォントをまとめたファイル)のうち使うもの。それ以外は 0
        float weight;     // 可変フォントの太さ(wght 軸。100〜900)。0 なら 400(軸の範囲に無ければ軸の既定)
        u32 reserved[ 2 ];
    };
    static_assert( sizeof( font_info ) == 16 );
}
