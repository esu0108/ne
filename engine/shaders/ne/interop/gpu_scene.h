// 常駐描画シーン(GPU Scene)のバッファの並び。C++ は render::gpu_scene が書き、シェーダーは ne/gpu_scene.hlsli で読む。
// どのバッファも ByteAddressBuffer として、Load<T>( 番号 * sizeof( T ) ) で読む(raw バッファの並びは C++ と同じ4バイト境界)。
#ifndef NE_INTEROP_GPU_SCENE_H
#define NE_INTEROP_GPU_SCENE_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        // instance_meshes(u32): 下位 24bit がメッシュ番号、上位 8bit がフラグ
        static const uint instance_mesh_bits = 24;
        static const uint instance_flag_cast_shadows = 1u << 0;   // 影を落とす
        static const uint instance_flag_static = 1u << 1;         // 静的なもの(GBuffer のフラグにもなる)
        static const uint instance_flag_ground = 1u << 2;         // 地面として扱うもの(GBuffer のフラグにもなる)

        // instances: 1インスタンス
        struct instance
        {
            affine_rows world;
            float3 bounds_center;   // ワールド空間の境界球(GPU カリング用)
            float  bounds_radius;
        };
        NE_SHADER_SIZE( instance, 64 );

        // instance_lightmaps: インスタンスごとのライトマップ(instances と同じ番号。ne/render/lightmaps.h)。
        // page が invalid_index なら無し。ページの UV = メッシュのライトマップの UV × scale_offset.xy + scale_offset.zw
        struct instance_lightmap
        {
            float4 scale_offset;
            uint   page;
            uint   uvs;        // メッシュのライトマップの UV(float2 × 頂点)のバインドレス番号。読み込み中・無ければ invalid_index
            uint   padding0;
            uint   padding1;
        };
        NE_SHADER_SIZE( instance_lightmap, 32 );

        // previous_worlds: インスタンスごとの前のフレームのワールド行列(affine_rows。instances と同じ番号)。
        // そのフレームに動かなかったインスタンスは world と同じ

        // instance_deforms: インスタンスごとの変形済みの頂点(instances と同じ番号)。
        // 変形の compute shader が毎フレーム書いた頂点(メッシュ空間)を、頂点シェーダーがメッシュの頂点の代わりに読む。
        // base が invalid_index なら、スキンが無い(メッシュの頂点をそのまま読む)
        struct instance_deform
        {
            uint base;                 // 変形済みの頂点の領域の中の、このインスタンスの先頭(頂点の番号)
            uint positions;            // バインドレス番号: このフレームの位置(float3)
            uint previous_positions;   // バインドレス番号: 前のフレームの位置(モーションベクトル用。最初のフレームは positions と同じ)
            uint attributes;           // バインドレス番号: 属性(vertex_attributes。法線と接線を変形したもの)
        };
        NE_SHADER_SIZE( instance_deform, 16 );

        // mesh_draws: メッシュごとの描画グループの範囲。LOD l のサブメッシュ s は first_group + l × group_count + s
        struct mesh_draws
        {
            uint first_group;
            uint group_count;   // 1 つの LOD のサブメッシュの数
            uint lod_count;     // LOD の数(1 以上。描画グループが無ければ 0)
            uint padding0;
        };
        NE_SHADER_SIZE( mesh_draws, 16 );

        // lod_states: インスタンスごとの LOD の状態(u32): 下位 8bit が今の LOD、次の 8bit が切り替える前の LOD、上位 16bit が
        // 切り替えの進み具合(unorm16。65535 で終わり)。前の LOD と今の LOD が違い、進み具合が 65535 より小さい間は両方をディザで描く
        static const uint lod_state_progress_shift = 16;
        static const uint lod_state_progress_max = 0xFFFFu;

        // 可視リストの項目(u32): 下位 24bit がインスタンス番号。フェード中の組では、次の 7bit が進み具合(0〜127)、
        // 最上位 bit が向き(1 = 入ってくる LOD、0 = 出ていく LOD)。普通の組では上位 8bit は 0
        static const uint visible_instance_mask = 0x00FFFFFFu;
        static const uint visible_fade_shift = 24;
        static const uint visible_fade_in = 1u << 31;

        // draw_group::flags
        static const uint draw_group_flag_fade = 1u << 0;           // フェード中の組
        static const uint draw_group_flag_double_sided = 1u << 1;   // マテリアルが両面(裏面も描く。カリングの範囲が分かれる)
        static const uint draw_group_flag_alpha_mask = 1u << 2;     // マテリアルがアルファで抜く(ベースカラーのアルファ < alpha_cutoff を捨てる)

        // 組のマテリアルの種類(描くパイプラインが変わるもの): ビット 0 が両面、ビット 1 がアルファで抜く。
        // カリングは種類ごとに範囲を分けてコマンドを詰める
        static const uint material_class_opaque = 0u;
        static const uint material_class_double_sided = 1u;
        static const uint material_class_alpha_mask = 2u;
        static const uint material_class_alpha_mask_double_sided = 3u;
        static const uint material_class_count = 4u;

        inline uint material_class_of( uint group_flags )
        {
            return ( ( group_flags & draw_group_flag_double_sided ) != 0 ? material_class_double_sided : 0u ) |
                   ( ( group_flags & draw_group_flag_alpha_mask ) != 0 ? material_class_alpha_mask : 0u );
        }

        // groups: (メッシュ, LOD, サブメッシュ) ごとの描画グループ。前半が普通の組、後半が同じ並びのフェード中の組
        // (LOD を切り替えている間のインスタンス。GBuffer はディザで捨てるピクセルシェーダーで描く)
        struct draw_group
        {
            uint4 index_buffer;     // D3D12_INDEX_BUFFER_VIEW(アドレスの下位・上位、大きさ、DXGI_FORMAT)
            uint  index_count;
            uint  first_index;
            uint  visible_base;     // 可視リストの中で、このグループが使う範囲の先頭
            uint  positions;        // バインドレス番号
            uint  attributes;
            uint  materials;
            uint  material_index;
            float lod_error;        // この LOD の、元のメッシュとの形の差(メッシュ空間の距離。LOD 0 は 0)
            uint  lod;              // LOD(デバッグ表示)
            uint  fade_group;       // 普通の組: 同じ (メッシュ, LOD, サブメッシュ) のフェード中の組の番号 / フェード中の組: 自分
            uint  flags;            // draw_group_flag_*
            uint  index_data;       // インデックスバッファのバインドレス番号(u32。レイが当たった三角形の頂点を読む)
        };
        NE_SHADER_SIZE( draw_group, 64 );
    }
}

#endif
