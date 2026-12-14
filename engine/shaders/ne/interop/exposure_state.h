// スロット exposure のバッファ(露出の状態)。ne.exposure が書き、ne.tonemap などが読む。フレームをまたいで持つ
#ifndef NE_INTEROP_EXPOSURE_STATE_H
#define NE_INTEROP_EXPOSURE_STATE_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        struct exposure_state
        {
            float multiplier;          // scene_color に掛ける露出の倍率
            float ev100;
            float average_luminance;   // 自動露出の目標にした平均輝度
            float initialized;         // 1 なら前のフレームの値から順応する(0 なら即座に合わせる)
        };
        NE_SHADER_SIZE( exposure_state, 16 );
    }
}

#endif
