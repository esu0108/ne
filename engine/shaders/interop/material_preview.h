// material_preview.hlsl と ne.material_preview(features/material_preview.cpp)が共有する定義
#ifndef NE_INTEROP_MATERIAL_PREVIEW_H
#define NE_INTEROP_MATERIAL_PREVIEW_H

#include "ne/interop/environment.h"
#include "ne/interop/material.h"
#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        // 球の分け方(頂点シェーダーが頂点番号から作る。頂点の数は rings × segments × 6)
        static const uint material_preview_rings = 48;
        static const uint material_preview_segments = 96;

        // フレームの定数(b1)。カメラはビューの定数(b2。ne/interop/view.h)
        struct material_preview_frame
        {
            float3   light_direction;      // 光が進む向き(正規化済み)
            uint     flags;                // draw_group_flag_double_sided / draw_group_flag_alpha_mask
            float3   light_illuminance;    // 照度(線形 RGB)
            float    padding;
            environment_light environment; // 環境光
            material surface;              // 描くマテリアル(テクスチャはバインドレス番号)
        };
        NE_SHADER_SIZE( material_preview_frame, 336 );
    }
}

#endif
