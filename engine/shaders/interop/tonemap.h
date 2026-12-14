// tonemap.hlsl と ne.tonemap(features/tonemap.cpp)が共有する定義
#ifndef NE_INTEROP_TONEMAP_H
#define NE_INTEROP_TONEMAP_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        static const uint tonemap_group_size = 8;   // 8x8 ピクセル

        // トーンマッピングの方式(tonemap_constants::op)
        static const uint tonemap_agx = 0;
        static const uint tonemap_neutral = 1;   // Khronos PBR Neutral
        static const uint tonemap_none = 2;      // 0〜1 に切るだけ

        // ルート定数(b0)
        struct tonemap_constants
        {
            uint  color;
            uint  bloom;      // invalid_index なら混ぜない
            uint  exposure;   // 露出のバッファ。invalid_index なら倍率 1
            uint  width;
            uint  height;
            uint  op;         // tonemap_agx / tonemap_neutral / tonemap_none
            float bloom_strength;
            float peak;       // 出せる最大(SDR は 1、HDR10 は peak / paper_white)
        };
        NE_SHADER_SIZE( tonemap_constants, 32 );
    }
}

#endif
