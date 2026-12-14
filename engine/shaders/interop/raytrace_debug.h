// raytrace_debug.hlsl と ne.debug.raytrace(features/debug_view.cpp)が共有する定義
#ifndef NE_INTEROP_RAYTRACE_DEBUG_H
#define NE_INTEROP_RAYTRACE_DEBUG_H

#include "ne/interop/raytracing.h"

namespace ne
{
    namespace shader
    {
        static const uint raytrace_debug_group_size = 8;   // 8x8 ピクセル

        static const uint raytrace_debug_surface = 0;   // 基本色 × 視線との角度 + 自己発光
        static const uint raytrace_debug_faces = 1;     // DXR の表(緑)と裏(赤)

        // ルート定数(b0)
        struct raytrace_debug_constants
        {
            raytracing_scene scene;
            uint width;
            uint height;
            uint mode;   // raytrace_debug_*
        };
        NE_SHADER_SIZE( raytrace_debug_constants, 36 );
    }
}

#endif
