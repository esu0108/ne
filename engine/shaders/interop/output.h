// output.hlsl と ne.output(features/output.cpp)が共有する定義
#ifndef NE_INTEROP_OUTPUT_H
#define NE_INTEROP_OUTPUT_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        // ルート定数(b0)
        struct output_constants
        {
            uint source;        // scene_color(Texture2D のバインドレス番号)
            uint encode_srgb;   // 1 ならここで sRGB に符号化する
        };
        NE_SHADER_SIZE( output_constants, 8 );
    }
}

#endif
