// local_shadow.hlsl と ne.local_shadows(features/local_shadows.cpp)が共有する定義
#ifndef NE_INTEROP_LOCAL_SHADOW_H
#define NE_INTEROP_LOCAL_SHADOW_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        // 静的なレイヤーをコピーするときのルート定数(b0)
        struct local_shadow_copy_constants
        {
            uint source;   // 静的な物だけのアトラス(Texture2D のバインドレス番号。同じ場所の区画を読む)
        };
        NE_SHADER_SIZE( local_shadow_copy_constants, 4 );
    }
}

#endif
