// 照度のボリューム(ne/render/irradiance_volume.h)のブリックの並びと、プローブのテクセル。C++ とシェーダーが同じ定義を使う。
//
// - ブリックは 4³ のセルの角に 5³ のプローブを持つ(縁のプローブは隣のブリックと同じ位置。三線形の補間をブリックの中だけで済ませる)。
//   プローブの番号は x + 5 × ( y + 5 × z )。
// - ブリックの参照(u32): irradiance_entry_empty なら値が無い。irradiance_entry_node のフラグがあれば、下の 31 ビットがノード
//   (8 つの子の参照の並び。子の番号は x + 2y + 4z)の番号。フラグが無ければ葉のブリックの番号。
// - GPU では 1 つのプローブの SH L1(ne/interop/sh.h の sh_l1::rgb)を、RGBA16F の 3 枚の 2D テクスチャ(アトラス)に分けて持つ:
//     t0 = ( r0, g0, b0, r1 )  t1 = ( g1, b1, r2, g2 )  t2 = ( b2, r3, g3, b3 )(数字は係数の並び)
//   アトラスの中の 1 つのブリックは 25 × 5 テクセル。z = 0〜4 の面(5 × 5)を横に並べる。読むときは x と y をテクスチャの
//   双線形の補間に任せ、z は隣の 2 つの面を読んで混ぜる。ブリックは左上から横に atlas_row_bricks 個ずつ並ぶ。
// - スロット irradiance_volumes(ne.irradiance_volume が書く): irradiance_volume_header の後に irradiance_volume_gpu × count
#ifndef NE_INTEROP_IRRADIANCE_VOLUME_H
#define NE_INTEROP_IRRADIANCE_VOLUME_H

#include "ne/interop/sh.h"
#include "ne/interop/types.h"

#ifdef __HLSL_VERSION
#define NE_IRRADIANCE_VOLUME_FN
#else
#define NE_IRRADIANCE_VOLUME_FN inline
#endif

namespace ne
{
    namespace shader
    {
        static const uint irradiance_brick_cells = 4;          // ブリックの一辺のセルの数
        static const uint irradiance_brick_probes = 5;         // ブリックの一辺のプローブの数
        static const uint irradiance_brick_probe_count = 125;  // 1 つのブリックのプローブの数
        static const uint irradiance_max_levels = 5;           // レベルの数の上限
        static const uint irradiance_entry_empty = 0xFFFFFFFFu;
        static const uint irradiance_entry_node = 0x80000000u;

        static const uint max_irradiance_volumes = 8;            // 読むボリュームの数の上限
        static const uint irradiance_atlas_brick_width = 25;     // アトラスの中のブリックの幅(テクセル。z の 5 つの面を横に並べる)
        static const uint irradiance_atlas_brick_height = 5;     // アトラスの中のブリックの高さ(テクセル)
        static const uint irradiance_atlas_max_row_bricks = 655; // アトラスの 1 行のブリックの数の上限(幅 16384 テクセルまで)

        struct irradiance_volume_header
        {
            uint count;   // ボリュームの数
            uint padding0;
            uint padding1;
            uint padding2;
        };
        NE_SHADER_SIZE( irradiance_volume_header, 16 );

        struct irradiance_volume_gpu
        {
            affine_rows to_local;        // ワールド → ボリュームのローカル
            float3 size;                 // ボリュームの大きさ(ローカル。メートル)
            float coarse_spacing;        // レベル 0 のプローブの間隔(メートル)
            uint3 top_counts;            // レベル 0 の各軸のブリックの数
            uint levels;                 // レベルの数
            uint tree;                   // 参照の表(u32。レベル 0 の参照の後にノードの参照。バインドレス番号)
            uint node_offset;            // 表の中のノードの参照の始まり(u32 の数)
            uint bricks;                 // 葉のブリックの位置とレベル(uint4 × 葉のブリック。xyz 位置、w レベル。バインドレス番号)
            uint atlas_row_bricks;       // アトラスの 1 行のブリックの数
            uint atlas0;                 // アトラス(t0・t1・t2。バインドレス番号)
            uint atlas1;
            uint atlas2;
            float bias;                  // 読む位置を法線の向きへずらす距離(メートル。視線の向きへはその半分)
            float2 atlas_inverse_size;   // 1 ÷ アトラスの大きさ(テクセル)
            float fade;                  // ボリュームの端からこの距離(メートル)で、重みを 0 から 1 にする
            uint padding0;
        };
        NE_SHADER_SIZE( irradiance_volume_gpu, 128 );

        struct irradiance_texels
        {
            float4 t0;
            float4 t1;
            float4 t2;
        };

        // ブリックの中のプローブ p(0〜4)の番号
        NE_IRRADIANCE_VOLUME_FN uint irradiance_probe_index( uint3 p )
        {
            return p.x + irradiance_brick_probes * ( p.y + irradiance_brick_probes * p.z );
        }

        // ノードの中の子 c(0〜1)の番号
        NE_IRRADIANCE_VOLUME_FN uint irradiance_child_index( uint3 c )
        {
            return c.x + 2u * c.y + 4u * c.z;
        }

        // アトラスの中の葉のブリック brick の左上(テクセル)
        NE_IRRADIANCE_VOLUME_FN uint2 irradiance_atlas_origin( uint brick, uint row_bricks )
        {
            return uint2( ( brick % row_bricks ) * irradiance_atlas_brick_width, ( brick / row_bricks ) * irradiance_atlas_brick_height );
        }

        NE_IRRADIANCE_VOLUME_FN irradiance_texels irradiance_texels_of( sh_l1::rgb sh )
        {
            irradiance_texels t;
            t.t0 = float4( sh.r.x, sh.g.x, sh.b.x, sh.r.y );
            t.t1 = float4( sh.g.y, sh.b.y, sh.r.z, sh.g.z );
            t.t2 = float4( sh.b.z, sh.r.w, sh.g.w, sh.b.w );
            return t;
        }

        NE_IRRADIANCE_VOLUME_FN sh_l1::rgb irradiance_sh_of( float4 t0, float4 t1, float4 t2 )
        {
            sh_l1::rgb sh;
            sh.r = float4( t0.x, t0.w, t1.z, t2.y );
            sh.g = float4( t0.y, t1.x, t1.w, t2.z );
            sh.b = float4( t0.z, t1.y, t2.x, t2.w );
            return sh;
        }
    }
}

#undef NE_IRRADIANCE_VOLUME_FN

#endif
