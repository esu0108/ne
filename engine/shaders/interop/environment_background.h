// environment_background.hlsl と ne.environment_background(features/environment_background.cpp)が共有する定義
#ifndef NE_INTEROP_ENVIRONMENT_BACKGROUND_H
#define NE_INTEROP_ENVIRONMENT_BACKGROUND_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        static const uint environment_background_group_size = 8;   // 8x8

        // ルート定数(b0)
        struct environment_background_constants
        {
            uint color;    // scene_color(入力)
            uint depth;    // scene_depth
            uint width;
            uint height;
        };
        NE_SHADER_SIZE( environment_background_constants, 16 );

        // フレームの定数(b1)。視線の向きはビューの定数(b2。ne/interop/view.h)から求める
        struct environment_background_frame
        {
            float2   rotation;                  // 回転の cos、sin
            float    intensity;
            uint     cube;                      // 背景の環境のキューブマップ(g_cube_textures)
        };
        NE_SHADER_SIZE( environment_background_frame, 16 );
    }
}

#endif
