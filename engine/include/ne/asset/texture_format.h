#pragma once

// 変換済みテクスチャファイル(.ntex)の形式。ne_cook が書き出し、エンジンが読み込む。
//
// ファイルの構成:
//   file_header
//   mip_entry × mip_count     (mip 0 が最大)
//   各 mip のデータ           (16 バイト境界に揃える)
//
// 各 mip はブロック(BC は 4×4 ピクセル)の行を row_pitch バイトずつ詰めて並べる(GPU の行の揃えは読み込み側で行う)。
// リトルエンディアン。

#include "ne/asset/chunk_file.h"
#include "ne/core/guid.h"
#include "ne/core/types.h"

#include <optional>
#include <string_view>

namespace ne::asset::texture_format
{
    inline constexpr u32 magic = chunk_file::make_fourcc( 'N', 'E', 'T', 'X' );
    inline constexpr u32 version = 1;
    inline constexpr u32 data_alignment = 16;
    inline constexpr u32 max_mips = 16;

    enum class pixel_format : u32
    {
        bc7_srgb = 1,   // BC7 の sRGB(色。基本色・自己発光)
        bc7 = 2,        // 線形のデータ(ORM: R = AO、G = roughness、B = metallic)
        bc5 = 3,        // 法線(接線空間の xy。z は sqrt( 1 - x² - y² ))
    };

    // テクスチャの用途(変換の仕方と、マテリアルでの意味)
    enum class usage : u32
    {
        base_color = 0,
        normal = 1,
        orm = 2,
        emissive = 3,
    };

    // 用途の名前(メタファイルの usage。base_color・normal・orm・emissive)
    constexpr std::string_view usage_name( usage u ) noexcept
    {
        switch( u )
        {
        case usage::base_color: return "base_color";
        case usage::normal: return "normal";
        case usage::orm: return "orm";
        case usage::emissive: return "emissive";
        }
        return "base_color";
    }

    // すべての用途(メニューの並び)と、メタファイルに無いときの用途
    inline constexpr usage all_usages[] = { usage::base_color, usage::normal, usage::orm, usage::emissive };
    inline constexpr usage default_usage = usage::base_color;

    constexpr std::optional<usage> parse_usage( std::string_view name ) noexcept
    {
        for( const usage u : all_usages )
        {
            if( usage_name( u ) == name )
            {
                return u;
            }
        }
        return std::nullopt;
    }

    struct file_header
    {
        u32 magic;
        u32 version;
        guid asset_guid;
        pixel_format format;
        u32 width;
        u32 height;
        u32 mip_count;
        usage texture_usage;
        u32 reserved[ 3 ];
    };
    static_assert( sizeof( file_header ) == 56 );

    struct mip_entry
    {
        u64 offset;      // ファイルの先頭からの位置(バイト)
        u64 size;        // 大きさ(バイト。row_pitch × rows)
        u32 width;       // 幅(ピクセル)
        u32 height;
        u32 row_pitch;   // ブロックの 1 行のバイト数
        u32 rows;        // ブロックの行の数
    };
    static_assert( sizeof( mip_entry ) == 32 );

    // 1ブロック(4×4 ピクセル)のバイト数。BC5 / BC7 はどちらも 16
    constexpr u32 block_bytes( pixel_format ) noexcept
    {
        return 16;
    }
}
