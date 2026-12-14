#pragma once

// 変換済みの環境(.nibl)の形式。ne_cook が HDR のパノラマから書き出し、エンジンが読み込む(render::environment_assets)。
// 中身は、スペキュラの環境光(GGX でプリフィルタしたキューブマップ)とディフューズの環境光(SH)。
// split-sum の BRDF の表は環境に依らないので、ここには入れない(エンジンの共通のデータ。ne/asset/brdf_lut_format.h)。
//
// チャンクのファイル(ne/asset/chunk_file.h):
//   EINF  environment_info
//   ESH9  sh_coefficient × 9(照度 ÷ π。下の基底)
//   ECUB  キューブマップ(BC6H): 面(+X、-X、+Y、-Y、+Z、-Z)ごとに mip 0 から順に、各 mip はブロックの行を詰めて並べる
//
// 座標は ne の向き(右手系・Y が上)。キューブマップの面は Direct3D の TextureCube の決まり(左手系)なので、
// ne の向き (x, y, z) は (x, y, -z) で読む(shaders/ne/environment.hlsli)。SH は ne の向き。
// mip m の roughness(見た目の roughness。α = r²)は m ÷ ( mip_count − 1 )。
//
// SH の基底と並びは ne/interop/sh.h(shader::sh9_basis_at())。ディフューズ = albedo × max( 0, Σ sh[ i ] × Y_i( N ) )

#include "ne/asset/chunk_file.h"
#include "ne/core/types.h"

#include <algorithm>

namespace ne::asset::environment_format
{
    inline constexpr u32 magic = chunk_file::make_fourcc( 'N', 'E', 'E', 'V' );
    inline constexpr u32 version = 1;

    inline constexpr u32 chunk_info = chunk_file::make_fourcc( 'E', 'I', 'N', 'F' );
    inline constexpr u32 chunk_sh = chunk_file::make_fourcc( 'E', 'S', 'H', '9' );
    inline constexpr u32 chunk_cube = chunk_file::make_fourcc( 'E', 'C', 'U', 'B' );

    inline constexpr u32 face_count = 6;
    inline constexpr u32 sh_count = 9;
    inline constexpr u32 max_mips = 16;

    // キューブマップの形式(BC6H だけ。ne_cook が GPU で圧縮する)
    enum class pixel_format : u32
    {
        bc6h = 1,   // BC6H_UF16(4 × 4 ピクセル 16 バイト。面の一辺は 4 の倍数)
    };

    struct environment_info
    {
        pixel_format format;
        u32 face_size;   // キューブマップの面の一辺(ピクセル)
        u32 mip_count;
        u32 padding = 0;
    };
    static_assert( sizeof( environment_info ) == 16 );

    struct sh_coefficient
    {
        float r, g, b;
    };
    static_assert( sizeof( sh_coefficient ) == 12 );

    // 1 つの面の 1 つの mip の並び(ブロックの行を詰める。4 × 4 より小さい mip も 1 ブロック)
    struct subresource_layout
    {
        u32 row_pitch;   // ブロックの 1 行のバイト数
        u32 rows;        // ブロックの行の数
        u64 size() const noexcept { return u64{ row_pitch } * rows; }
    };

    constexpr subresource_layout layout_of( u32 face_size, u32 mip ) noexcept
    {
        const u32 blocks = ( std::max( face_size >> mip, 1u ) + 3 ) / 4;
        return { blocks * 16, blocks };
    }

    // キューブマップの全体のバイト数(面 × mip)
    constexpr u64 cube_size( u32 face_size, u32 mip_count ) noexcept
    {
        u64 total = 0;
        for( u32 mip = 0; mip < mip_count; ++mip )
        {
            total += layout_of( face_size, mip ).size();
        }
        return total * face_count;
    }
}
