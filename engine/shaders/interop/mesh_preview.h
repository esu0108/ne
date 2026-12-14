// mesh_preview.hlsl と ne.mesh_preview(features/mesh_preview.cpp)が共有する定義
#ifndef NE_INTEROP_MESH_PREVIEW_H
#define NE_INTEROP_MESH_PREVIEW_H

#include "ne/interop/environment.h"
#include "ne/interop/material.h"
#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        // 見せ方(mesh_preview_frame::mode。render::mesh_preview_mode と同じ値)
        static const uint mesh_preview_mode_material = 0;      // マテリアルで光を当てる
        static const uint mesh_preview_mode_normals = 1;       // 法線(xyz × 0.5 + 0.5)
        static const uint mesh_preview_mode_tangents = 2;      // 接線(xyz × 0.5 + 0.5)
        static const uint mesh_preview_mode_uv_checker = 3;    // UV の市松模様
        static const uint mesh_preview_mode_submeshes = 4;     // サブメッシュごとの色
        static const uint mesh_preview_mode_lods = 5;          // LOD の段ごとの色
        static const uint mesh_preview_mode_bone_weights = 6;  // 選んだボーンの重み(選んでいなければ影響するボーンの数)

        // ブレンドシェイプの重みを渡せる数(これより後ろのターゲットは既定の形のまま)
        static const uint mesh_preview_max_morph_targets = 256;
        // マテリアルを渡せるスロットの数(これより後ろのスロットは既定の白)
        static const uint mesh_preview_max_materials = 32;

        // フレームの定数(b1)。カメラはビューの定数(b2。ne/interop/view.h)
        struct mesh_preview_frame
        {
            float3   light_direction;      // 光が進む向き(正規化済み)
            uint     mode;                 // mesh_preview_mode_*
            float3   light_illuminance;    // 照度(線形 RGB)
            uint     lod;                  // 描く LOD の段(LOD の色)
            environment_light environment; // 環境光
            uint     positions;            // バインドレス番号: float3 × 頂点数
            uint     attributes;           // バインドレス番号: vertex_attributes × 頂点数
            uint     material_count;       // materials に入れたスロットの数
            uint     skin;                 // バインドレス番号: skin_vertex × 頂点数。invalid_index ならスキン無し
            uint     morph_ranges;         // バインドレス番号: u32 × ( 頂点数 + 1 )。invalid_index ならブレンドシェイプ無し
            uint     morph_deltas;         // バインドレス番号: morph_delta
            uint     morph_count;          // morph_weights に入れたターゲットの数(mesh_preview_max_morph_targets まで)
            uint     selected_joint;       // 重みを見るボーン(スキンのジョイントの番号)。invalid_index なら影響するボーンの数で塗る
            float4   morph_weights[ mesh_preview_max_morph_targets / 4 ];   // ターゲットごとの 重み − 既定の重み(4 つずつ)
            material materials[ mesh_preview_max_materials ];              // スロットごとのマテリアル(テクスチャはバインドレス番号)
        };
        NE_SHADER_SIZE( mesh_preview_frame, 1280 + 112 * 32 );

        // サブメッシュ 1 つの描画(b0 のルート定数)
        struct mesh_preview_draw
        {
            uint submesh;         // サブメッシュの番号(サブメッシュの色)
            uint material;        // マテリアルのスロット(mesh_preview_frame::materials の中。無ければ invalid_index で既定の白)
            uint flags;           // draw_group_flag_double_sided / draw_group_flag_alpha_mask
            uint padding;
        };
        NE_SHADER_SIZE( mesh_preview_draw, 16 );
    }
}

#endif
