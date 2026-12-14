// forward.hlsl と ne.forward(features/forward.cpp)が共有する定義
#ifndef NE_INTEROP_FORWARD_H
#define NE_INTEROP_FORWARD_H

#include "ne/interop/environment.h"
#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        // フレームの定数(b1)。ルート定数(b0)は draw_constants(ne/interop/draw.h)、カメラの値はビューの定数(b2。ne/interop/view.h)
        struct forward_frame
        {
            float3   light_direction;      // 光が進む向き(正規化済み)
            uint     shadow_cascades;      // スロット shadow_cascades。invalid_index なら影なし
            float3   light_illuminance;    // 照度(線形 RGB)
            uint     shadow_map;           // スロット directional_shadow
            environment_light environment;   // 環境光
        };
        NE_SHADER_SIZE( forward_frame, 224 );

        // MSAA の resolve(forward_resolve_ps。ルート定数 b0): 見本ごとの色・モーション・深度(Texture2DMS の bindless の番号)
        struct forward_resolve_constants
        {
            uint color;
            uint motion;
            uint depth;
            uint samples;   // 2 / 4 / 8
        };
        NE_SHADER_SIZE( forward_resolve_constants, 16 );
    }
}

#endif
