#pragma once

// 照度のボリュームの形式(.nirvol。種類 "irradiance_volume")。エディタがライトマップと一緒にベイクして書き出す。
//
// プローブは疎な階層のブリックに並ぶ(並びと参照の決まりは ne/interop/irradiance_volume.h)。レベル 0 のブリックは、ボリューム
// (ローカルの [-size/2, size/2])の −size/2 の角から一辺 brick_cells × coarse_spacing の格子に並び、レベルが 1 つ増えるごとに
// プローブの間隔が半分になる(子は 8 つ)。値を持つのは葉のブリックだけ。
//
// チャンク(ne/asset/chunk_file.h):
//   VINF  volume_info
//   VTOP  u32 × top_counts の積(レベル 0 のブリックごとの参照。番号は x が最も速く、次に y、z)
//   VNOD  u32 × 8 × node_count(ノードごとの 8 つの子の参照)
//   VBRK  brick_info × brick_count(葉のブリックのレベルと位置)
//   VPRB  probe × brick_probe_count × brick_count(VBRK と同じ順。ブリックの中はプローブの番号の順)

#include "ne/asset/chunk_file.h"
#include "ne/core/types.h"

namespace ne::asset::irradiance_volume_format
{
    inline constexpr u32 magic = chunk_file::make_fourcc( 'N', 'E', 'I', 'V' );
    inline constexpr u32 version = 1;

    inline constexpr u32 chunk_info = chunk_file::make_fourcc( 'V', 'I', 'N', 'F' );
    inline constexpr u32 chunk_top = chunk_file::make_fourcc( 'V', 'T', 'O', 'P' );
    inline constexpr u32 chunk_nodes = chunk_file::make_fourcc( 'V', 'N', 'O', 'D' );
    inline constexpr u32 chunk_bricks = chunk_file::make_fourcc( 'V', 'B', 'R', 'K' );
    inline constexpr u32 chunk_probes = chunk_file::make_fourcc( 'V', 'P', 'R', 'B' );

    inline constexpr u32 brick_cells = 4;                                                // ブリックの一辺のセルの数(shader::irradiance_brick_cells)
    inline constexpr u32 brick_probes = brick_cells + 1;                                 // ブリックの一辺のプローブの数
    inline constexpr u32 brick_probe_count = brick_probes * brick_probes * brick_probes;  // 1 つのブリックのプローブの数(125)
    inline constexpr u32 max_levels = 5;                                                 // レベルの数の上限(shader::irradiance_max_levels)
    inline constexpr u32 max_top_axis = 4096;                                            // レベル 0 の 1 つの軸のブリックの数の上限
    inline constexpr u32 max_bricks = 1u << 18;                                          // 葉のブリックの数の上限
    inline constexpr u32 max_nodes = 1u << 18;                                           // ノードの数の上限

    inline constexpr u32 entry_empty = 0xFFFFFFFFu;   // 値が無い
    inline constexpr u32 entry_node = 0x80000000u;    // 下の 31 ビットがノードの番号

    struct volume_info
    {
        float size[ 3 ];        // ボリュームの大きさ(ローカル。メートル)
        u32 levels;             // レベルの数(1〜max_levels)
        float world[ 16 ];      // ボリュームのローカルからワールドへの変換(列優先)
        float coarse_spacing;   // レベル 0 のプローブの間隔(メートル)
        u32 top_counts[ 3 ];    // レベル 0 の各軸のブリックの数
        u32 brick_count;        // 葉のブリックの数
        u32 node_count;         // ノードの数
        u32 reserved[ 2 ];
    };
    static_assert( sizeof( volume_info ) == 112 );

    struct brick_info
    {
        u32 level;        // レベル
        u32 coord[ 3 ];   // レベル level のブリックの格子の位置
    };
    static_assert( sizeof( brick_info ) == 16 );

    // 1 つのプローブ: GPU の 3 枚のテクセル(t0・t1・t2)の RGBA の順の half
    struct probe
    {
        u16 values[ 12 ];
    };
    static_assert( sizeof( probe ) == 24 );

    inline constexpr u32 brick_bytes = brick_probe_count * static_cast<u32>( sizeof( probe ) );   // 1 つのブリックのバイト数(3000)
}
