// motion_blur.hlsl と ne.motion_blur(features/motion_blur.cpp)が共有する定義
#ifndef NE_INTEROP_MOTION_BLUR_H
#define NE_INTEROP_MOTION_BLUR_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        // タイルの大きさ(ピクセル)。ぼかしの半径の上限でもある(近傍 3x3 のタイルしか見ないため)
        static const uint motion_blur_tile_size = 32;
        // タイルのパスは 16x16 のスレッドで、1 スレッドが 2x2 ピクセル
        static const uint motion_blur_tile_threads = 16;
        static const uint motion_blur_group_size = 8;   // 近傍のタイルと、ぼかしのパス

        // ルート定数(b0)。3 つのパスで共有し、使わない番号は invalid_index
        struct motion_blur_constants
        {
            uint  color;          // scene_color
            uint  depth;          // scene_depth
            uint  motion;         // motion_vectors。invalid_index なら、すべてカメラの動きを深度から求める
            uint  velocity;       // ピクセルごとの動き(タイルのパスが書く。xy = ピクセル、z = 1 / 深度)
            uint  tiles;          // タイルごとの最大の動き(xy)と最小の長さ(z)
            uint  neighbors;      // タイルの近傍 3x3 の最大の動きと最小の長さ
            uint  width;
            uint  height;
            uint  tiles_x;
            uint  tiles_y;
            uint  samples;        // ぼかしの読む数(偶数。中心の両側に半分ずつ)
            float scale;          // UV の動き → ピクセルの動き(シャッターの割合を掛けたもの)
            float max_radius;     // ぼかしの半径の上限(ピクセル。motion_blur_tile_size まで)
        };
        NE_SHADER_SIZE( motion_blur_constants, 52 );
    }
}

#endif
