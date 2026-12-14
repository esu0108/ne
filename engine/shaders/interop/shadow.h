// shadow.hlsl と ne.directional_shadows(features/shadows.cpp)が共有する定義
#ifndef NE_INTEROP_SHADOW_H
#define NE_INTEROP_SHADOW_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        // フレームの定数(b1、カスケードごと)。ルート定数(b0)は draw_constants(ne/interop/draw.h)
        struct shadow_frame
        {
            float4x4 view_projection;   // カスケードの ワールド → シャドウマップのクリップ空間
        };
        NE_SHADER_SIZE( shadow_frame, 64 );
    }
}

#endif
