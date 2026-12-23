// lightmap_bake.hlsl と ne.lightmaps のベイク(features/lightmaps.cpp)が共有する定義。
// ページ(1 辺 page_size のテクセル)ごとにベイクする。どのバッファもテクセルの行の順(y * page_size + x)。
//
//   テクセル(texels)  : lightmap_texel。物の面のどこをコピーするか(ラスターが書き、物に埋まったものはトレースの前にずらす)
//   集計(accum)       : lightmap_accum。レイの和(トレースがフレームごとに足す)
//   結果(resolved)    : lightmap_value。平均 → ノイズ除去 → 隙間を埋める(ピンポン)
//   詰めたもの(packed): 色 BC6H(4×4 のブロックの行の順)、続けて向き RGBA8 × テクセル数(読み戻す)
// 照度のボリュームのプローブ(まとまりごと):
//   位置(positions)       : float4 × プローブ(xyz ワールドの位置)
//   集計(probe accum)     : irradiance_probe_accum × プローブ(読み戻す)
#ifndef NE_INTEROP_LIGHTMAP_PASSES_H
#define NE_INTEROP_LIGHTMAP_PASSES_H

#include "ne/interop/raytracing.h"
#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        static const uint lightmap_group_size = 8;            // トレース・フィルタ・詰める: 8×8 のテクセル
        static const uint lightmap_raster_group_size = 64;    // ラスター: 1 スレッド 1 三角形

        // 詰めたものの色(BC6H)と向き(RGBA8)のバイト数。page_size は 4 の倍数
        inline uint lightmap_color_bytes( uint page_size ) { return page_size * page_size; }   // 16 バイト ÷ 16 テクセル
        inline uint lightmap_direction_bytes( uint page_size ) { return page_size * page_size * 4; }

        // テクセルのマーク(lightmap_texel::normal.w)
        static const float lightmap_texel_empty = 0.0f;
        static const float lightmap_texel_edge = 1.0f;       // 中心は三角形の外だが、テクセルが三角形にかかる(最も近い点をコピーする)
        static const float lightmap_texel_inside = 2.0f;     // 中心が三角形の中

        // ベイクするインスタンス(ページの中の 1 つの物)
        struct lightmap_target
        {
            affine_rows world;            // メッシュ → ワールド
            affine_rows normal_matrix;    // 法線(world の逆行列の転置。3x3 だけ使う)
            float4 scale_offset;          // ライトマップの UV → ページの UV
            uint positions;               // バインドレス番号(float3 × 頂点)
            uint attributes;              // vertex_attributes × 頂点
            uint lightmap_uvs;            // float2 × 頂点
            uint indices;                 // u32
            uint triangle_count;          // LOD 0 の三角形
            uint padding0;
            uint padding1;
            uint padding2;
        };
        NE_SHADER_SIZE( lightmap_target, 144 );

        struct lightmap_texel
        {
            float4 position;   // xyz ワールドの位置、w テクセルのワールドの大きさ(メートル)
            float4 normal;     // xyz 法線(補間した頂点の法線)、w マーク(lightmap_texel_*)
        };
        NE_SHADER_SIZE( lightmap_texel, 32 );

        struct lightmap_accum
        {
            float4 radiance;    // rgb 放射輝度の和、w 裏から当たったレイの数
            float4 direction;   // xyz 輝度 × 向きの和、w 輝度の和
        };
        NE_SHADER_SIZE( lightmap_accum, 32 );

        struct lightmap_value
        {
            float4 color;       // rgb 照度 ÷ π、w 1 なら値がある(0 は空・物の中)
            float4 direction;   // xyz 主な向き × 向きの偏り(長さ 0〜1)、w ベイクした法線の half Lambert(0.5 × n·xyz + 0.5)
        };
        NE_SHADER_SIZE( lightmap_value, 32 );

        // ラスター(ルート定数、u0 = texels)
        struct lightmap_raster_constants
        {
            uint targets;     // lightmap_target の表
            uint target;      // 描く物の番号
            uint page_size;
            uint edges;       // 0: 中心が中のテクセル、1: かかるだけのテクセル(まだ空のものだけ)
        };
        NE_SHADER_SIZE( lightmap_raster_constants, 16 );

        // 埋まったテクセルをずらす(ルート定数、u0 = texels)。テクセルの面に沿う向きに、テクセルの大きさだけレイを飛ばし、
        // 一番近い裏面(物の中から外へ出る所)があれば、見本の位置をその向こうへ動かす
        static const uint lightmap_relocate_directions = 8;
        struct lightmap_relocate_constants
        {
            raytracing_scene scene;
            uint page_size;
            uint padding0;
            uint padding1;
        };
        NE_SHADER_SIZE( lightmap_relocate_constants, 36 );

        // トレース(ルート定数、b1 = bake_lighting(太陽と空)、u0 = accum)
        struct lightmap_trace_constants
        {
            raytracing_scene scene;
            uint texels;
            uint page_size;
            uint first_sample;       // これまでの見本の数(向きを散らす)
            uint samples;            // このフレームの見本の数(テクセルごと)
            uint bounces;            // 経路で光を集める面の数の上限(1 なら最初に当たった面だけ)
        };
        NE_SHADER_SIZE( lightmap_trace_constants, 44 );

        // 平均・ノイズ除去・隙間を埋める・詰める(ルート定数、u0 = 書く先)
        struct lightmap_filter_constants
        {
            uint texels;
            uint source;         // accum(平均)/ lightmap_value(ほか)
            uint page_size;
            uint step;           // ノイズ除去の間隔(1, 2, 4, …)
            float sample_count;  // 平均: 見本の数
            float inside_ratio;  // 平均: 裏から当たったレイの割合がこれを超えたら物の中(値なし)
            uint padding0;
            uint padding1;
        };
        NE_SHADER_SIZE( lightmap_filter_constants, 32 );

        static const uint irradiance_probe_group_size = 64;   // プローブ: 1 スレッド 1 プローブ

        struct irradiance_probe_accum
        {
            float4 r;      // 赤の放射輝度 × SH L1 の基底の和(並びは ne/interop/sh.h)
            float4 g;
            float4 b;
            float4 back;   // x 最初に裏から当たった経路の数
        };
        NE_SHADER_SIZE( irradiance_probe_accum, 64 );

        // プローブのトレースと 0 にする(ルート定数、b1 = bake_lighting(トレースだけ)、u0 = accum)
        struct irradiance_probe_trace_constants
        {
            raytracing_scene scene;
            uint positions;
            uint probe_count;
            uint first_sample;   // これまでの見本の数
            uint samples;        // このフレームの見本の数(プローブごと)
            uint bounces;
        };
        NE_SHADER_SIZE( irradiance_probe_trace_constants, 44 );
    }
}

#endif
