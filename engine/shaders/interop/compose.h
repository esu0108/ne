// compose.hlsl と ne.compose(features/compose.cpp)が共有する定義
#ifndef NE_INTEROP_COMPOSE_H
#define NE_INTEROP_COMPOSE_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        // ルート定数(b0)
        struct compose_constants
        {
            uint  scene;         // scene_color(トーンマッピングの後。1 = 紙の白)。invalid_index なら黒
            uint  overlay;       // ui_overlay(premultiplied の sRGB の値)。invalid_index なら UI なし
            float paper_white;   // nit
            float ui_white;      // nit
            float peak;          // nit(これより明るい所は切る)
            float width;         // final_output の大きさ(scene_color の大きさが違っても読めるように)
            float height;
        };
        NE_SHADER_SIZE( compose_constants, 28 );
    }
}

#endif
