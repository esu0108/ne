#pragma once

// ライトマップ(.nlmap。種類 "lightmaps")の形式。エディタがベイクの結果を書き出し(元ファイル。向きは RGBA8)、
// ne_cook が向きを BC7 にする(変換後)。ファイルの構成はチャンク(ne/asset/chunk_file.h)。リトルエンディアン。
//
// ページ(resolution × resolution のテクスチャ)ごとに 2 枚: 色(BC6H 符号なし。照度 ÷ π)と向き(xyz 主な向き × 0.5 + 0.5、
// w ベイクした法線の half Lambert。ne/render/lightmaps.h)。どちらも mip 無し、ブロックの行の順に詰める。

#include "ne/asset/chunk_file.h"
#include "ne/core/types.h"

namespace ne::asset::lightmap_format
{
    using chunk_file::make_fourcc;

    inline constexpr u32 magic = make_fourcc( 'N', 'E', 'L', 'M' );
    inline constexpr u32 version = 1;

    inline constexpr u32 chunk_info = make_fourcc( 'I', 'N', 'F', 'O' );        // INFO チャンクの id(中身は lightmap_info が 1 つ)
    inline constexpr u32 chunk_color = make_fourcc( 'C', 'O', 'L', 'R' );       // COLR チャンクの id(中身は色のページを順に。color_page_bytes ずつ)
    inline constexpr u32 chunk_direction = make_fourcc( 'D', 'I', 'R', 'S' );   // DIRS チャンクの id(中身は向きのページを順に。direction_page_bytes ずつ)

    inline constexpr u32 max_resolution = 4096;
    inline constexpr u32 max_pages = 256;

    // 向きのテクスチャの持ち方
    enum class direction_encoding : u32
    {
        rgba8 = 0,   // RGBA8(元ファイル。エディタが書く)
        bc7 = 1,     // BC7(変換後)
    };

    struct lightmap_info
    {
        u32 page_count;
        u32 resolution;                // 解像度(1 辺のテクセル数。4 の倍数)
        direction_encoding direction;
        u32 reserved;
    };
    static_assert( sizeof( lightmap_info ) == 16 );

    // 1 ページのバイト数(BC6H / BC7 は 4×4 で 16 バイト)
    constexpr u64 color_page_bytes( u32 resolution ) noexcept { return u64{ resolution } * resolution; }
    constexpr u64 direction_page_bytes( u32 resolution, direction_encoding encoding ) noexcept
    {
        return u64{ resolution } * resolution * ( encoding == direction_encoding::rgba8 ? 4u : 1u );
    }
}
