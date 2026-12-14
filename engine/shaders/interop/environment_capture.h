// environment_capture.hlsl と ne.environment_capture(features/environment_capture.cpp)が共有する定義
#ifndef NE_INTEROP_ENVIRONMENT_CAPTURE_H
#define NE_INTEROP_ENVIRONMENT_CAPTURE_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        static const uint environment_capture_group_size = 8;
        static const uint environment_capture_texel_bytes = 12;   // float3

        // ルート定数(b0。u0 = 書く先。画素 (x, y) を ( y × width + x ) × 12 バイト目に float3 で)
        struct environment_capture_constants
        {
            uint color;   // scene_color(Texture2D)
            uint width;
            uint height;
            uint padding0;
        };
        NE_SHADER_SIZE( environment_capture_constants, 16 );
    }
}

#endif
