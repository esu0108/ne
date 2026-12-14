// taa.hlsl と ne.taa(features/taa.cpp)が共有する定義
#ifndef NE_INTEROP_TAA_H
#define NE_INTEROP_TAA_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        static const uint taa_group_size = 8;   // 8x8 ピクセル

        // ルート定数(b0)
        struct taa_constants
        {
            uint  color;            // scene_color(このフレーム、ジッターあり)
            uint  depth;            // scene_depth
            uint  motion;           // motion_vectors。invalid_index なら、すべてカメラの動きを深度から求める
            uint  history;          // 前のフレームの結果
            uint  width;
            uint  height;
            uint  history_valid;    // 0 なら履歴を使わない(最初のフレーム、大きさの変更、reset_history())
            uint  catmull_rom;      // 1 なら履歴を Catmull-Rom で読む(0 は双線形)
            float blend;            // このフレームの色を混ぜる割合
            float variance_gamma;   // 近傍の色の範囲(平均 ± gamma × 標準偏差)
        };
        NE_SHADER_SIZE( taa_constants, 40 );
    }
}

#endif
