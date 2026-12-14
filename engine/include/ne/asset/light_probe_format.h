#pragma once

// ライトプローブの形式。ボリュームのプローブは brick_size³(4³ = 64 個)のブリックに分け、ブリックを単位に読み込み・GPU に置く。
//
// ボリュームのインデックス(.nprobes。種類 "light_probes"): エンジン(エディタ)がベイクの結果を書き出し(元ファイル)、ne_cook がブリックごとの
// 子アセット(.nbrick。種類 "light_probe_brick"。GUID はインデックスの GUID とブリックの番号から決める)に分け、
// インデックスにはその GUID だけを残す(変換後)。元ファイルは volume_inline で、ブリックの中身をインデックスの中に持つ。
//
// インデックスのチャンク(ne/asset/chunk_file.h):
//   LINF  volume_info
//   LBRK  brick_entry × brick_count(値のあるブリック。番号の小さい順)
//   元ファイル(volume_inline)だけ:
//   LPRB  brick_bytes × brick_count(LBRK と同じ順。GPU のプローブのバッファと同じ並び(DDGI)。並びは ne/interop/light_probes.h)
//   LSTA  static_signature(ブリックごとの範囲は brick_entry::static_first / static_count)
//   LLIT  lighting_info × brick_count(brick_lighting のマークのあるものだけが意味を持つ)
//
// ブリックのチャンク:
//   LBIN  brick_info
//   LPRB  brick_bytes
//   LSTA  static_signature × static_count
//   LLIT  lighting_info(任意)
//
// プローブはボリューム(ローカルの [-size/2, size/2])を counts で等分したセルの中心に並ぶ。セル ( x, y, z ) はブリック
// ( x, y, z ) / brick_size の、ブリックの中の ( x, y, z ) % brick_size(番号は x が最も速く、次に y、z)。ブリックの番号も同じ順。
// ボリュームの端のブリックは counts を超える所を使わない(値は 0)。
// ボリュームの配置(world)・大きさ・数がシーンのボリュームと違えば、読み込んだ値は使わずにベイクし直す。
// 静的な物(境界球と、配置・メッシュ・マテリアル・テクスチャ・影を落とすかのハッシュ)は、実行中に静的な物が足された・消された・
// 動いた・回った・中身が変わったことを見分けるのに使う(同じなら描き直さない)。
// 太陽・環境がブリックの LLIT と違えば、そのブリックをベイクし直す。
// brick_entry::ambient は、ブリックを読み込んでいない間に使う粗い代わり(ブリックのプローブの 6 軸の照度 ÷ π の平均)。

#include "ne/asset/chunk_file.h"
#include "ne/core/guid.h"
#include "ne/core/types.h"

namespace ne::asset::light_probe_format
{
    inline constexpr u32 magic = chunk_file::make_fourcc( 'N', 'E', 'L', 'P' );
    inline constexpr u32 brick_magic = chunk_file::make_fourcc( 'N', 'E', 'L', 'B' );
    inline constexpr u32 version = 1;

    inline constexpr u32 chunk_info = chunk_file::make_fourcc( 'L', 'I', 'N', 'F' );
    inline constexpr u32 chunk_bricks = chunk_file::make_fourcc( 'L', 'B', 'R', 'K' );
    inline constexpr u32 chunk_brick_info = chunk_file::make_fourcc( 'L', 'B', 'I', 'N' );
    inline constexpr u32 chunk_probes = chunk_file::make_fourcc( 'L', 'P', 'R', 'B' );
    inline constexpr u32 chunk_static = chunk_file::make_fourcc( 'L', 'S', 'T', 'A' );
    inline constexpr u32 chunk_lighting = chunk_file::make_fourcc( 'L', 'L', 'I', 'T' );

    inline constexpr u32 probe_bytes = 1088;                                     // 1 つのプローブ(shader::light_probe_stride と同じ)
    inline constexpr u32 brick_size = 4;                                         // ブリックの一辺のプローブの数(shader::light_probe_brick_size)
    inline constexpr u32 brick_probes = brick_size * brick_size * brick_size;   // 1 つのブリックのプローブの数(4 × 4 × 4 = 64)
    inline constexpr u32 brick_bytes = brick_probes * probe_bytes;              // 1 つのブリックのバイト数(69632)
    inline constexpr u32 max_axis_probes = 1u << 14;                             // 1 つの軸のプローブの数の上限
    inline constexpr u32 max_bricks = 1u << 20;                                  // 1 つのボリュームのブリックの数の上限

    inline constexpr u32 volume_inline = 1u;   // volume_info::flags: ブリックの中身をインデックスが持つ(元ファイル)

    struct volume_info
    {
        u32 counts[ 3 ];      // 各軸のプローブの数
        u32 brick_count;      // ブリックの数(LBRK の要素の数)
        float size[ 3 ];      // ボリュームの大きさ(ローカル。メートル)
        u32 flags;            // フラグ(volume_inline)
        float world[ 16 ];    // ボリュームのローカルからワールドへの変換(列優先)
        float spacing;        // ベイクしたときのプローブの間隔(メートル。情報として持つだけ)
        u32 reserved[ 3 ];
    };
    static_assert( sizeof( volume_info ) == 112 );

    inline constexpr u32 brick_lighting = 1u;   // brick_entry::flags: LLIT の値がある
    inline constexpr u32 brick_ambient = 2u;    // brick_entry::flags: ambient がある(使えるプローブがあった)

    struct brick_entry
    {
        u32 index;              // ブリックの番号(x + bx × ( y + by × z )。bx, by は各軸のブリックの数)
        u32 flags;              // brick_lighting | brick_ambient
        u32 static_first;       // 元ファイルのとき: 効く静的な物の LSTA の中の範囲の始まり
        u32 static_count;
        guid brick;             // 変換後のとき: ブリックのアセットの GUID(元ファイルでは空)
        u16 ambient[ 6 ][ 4 ];  // 6 軸(+X, −X, +Y, −Y, +Z, −Z)の照度 ÷ π(half。rgb、a は 0)
    };
    static_assert( sizeof( brick_entry ) == 80 );

    struct brick_info
    {
        u32 index;           // ブリックの番号
        u32 static_count;
        u32 reserved[ 2 ];
    };
    static_assert( sizeof( brick_info ) == 16 );

    // 静的な物: 境界球を 1 mm 単位の整数にしたもの(近いかを調べる)と、中身のハッシュ(render::light_probe_static_hash()。
    // 実行のたびに同じ値になり、比べられる)
    struct static_signature
    {
        i32 center[ 3 ];
        i32 radius;
        u64 hash;
    };
    static_assert( sizeof( static_signature ) == 24 );

    // ベイクしたときの光(太陽と環境光。変わったら焼き直す判定に使う)
    struct lighting_info
    {
        float sun_direction[ 3 ];     // 太陽の光が進む向き
        float sun_illuminance[ 3 ];
        float sky_ambient[ 3 ];       // 空の環境光(RGB。環境マップが無いときの半球の色)
        float ground_ambient[ 3 ];
        guid environment;             // 環境マップのアセットの GUID(無ければ空)
        float environment_intensity;
        float environment_rotation;
        u32 reserved[ 2 ];
    };
    static_assert( sizeof( lighting_info ) == 80 );

    // プローブの数から、各軸のブリックの数を求める
    inline constexpr u32 bricks_along( u32 probes ) noexcept { return ( probes + brick_size - 1 ) / brick_size; }
}
