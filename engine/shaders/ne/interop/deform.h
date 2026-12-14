// GPU の変形(deform.hlsl。ブレンドシェイプとスキニング)の並び。C++ は常駐描画シーン(render::gpu_scene)と ne.scene_upload が使う
#ifndef NE_INTEROP_DEFORM_H
#define NE_INTEROP_DEFORM_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        static const uint deform_group_size = 64;   // 1スレッドが1頂点(Y はインスタンス)

        // ルート定数(b0)。変形するメッシュごとに1回の dispatch( 頂点 / 64, インスタンス数, 1 )
        struct deform_constants
        {
            uint vertex_count;
            uint first_job;      // jobs の中の、このメッシュのインスタンスの先頭
            uint positions;      // バインドレス番号: メッシュの位置(float3)
            uint attributes;     // バインドレス番号: メッシュの属性(vertex_attributes)
            uint skin;           // バインドレス番号: メッシュのスキン(skin_vertex)。invalid_index ならスキン無し
            uint palettes;       // バインドレス番号: スキンの行列(affine_rows)。インスタンスごとにジョイントの数だけ並ぶ
            uint jobs;           // バインドレス番号: deform_job
            uint morph_ranges;   // バインドレス番号: 頂点ごとの差分の範囲(u32 × ( 頂点数 + 1 ))。invalid_index ならブレンドシェイプ無し
            uint morph_deltas;   // バインドレス番号: morph_delta
            uint morph_weights;  // バインドレス番号: float(インスタンスごとにターゲットの数だけ。重み − 既定の重み)
        };
        NE_SHADER_SIZE( deform_constants, 40 );

        // 変形するインスタンス1つ
        struct deform_job
        {
            uint palette_offset;   // palettes の中の先頭(行列の番号)。invalid_index ならスキンしない(ブレンドシェイプだけ)
            uint base;             // 書き込む先の頂点の番号(スキン済みの頂点の領域)
            uint weights_offset;   // morph_weights の中の先頭。invalid_index ならブレンドシェイプを使わない
            uint padding;
        };
        NE_SHADER_SIZE( deform_job, 16 );

        // morph_deltas(メッシュの MRPD チャンク、asset::mesh_format::morph_delta と同じ並び)
        struct morph_delta
        {
            uint   target;
            float3 position;
            float3 normal;
            float3 tangent;
        };
        NE_SHADER_SIZE( morph_delta, 40 );

        // skin(メッシュの SKIN チャンク、asset::mesh_format::skin_vertex と同じ並び): ジョイント u16 × 4、重み unorm16 × 4
        struct skin_vertex
        {
            uint2 joints;    // 下位 16bit から順に
            uint2 weights;
        };
        NE_SHADER_SIZE( skin_vertex, 16 );
    }
}

#endif
