// exposure.hlsl と ne.exposure(features/exposure.cpp)が共有する定義
#ifndef NE_INTEROP_EXPOSURE_H
#define NE_INTEROP_EXPOSURE_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        // ヒストグラムの区分の数。clear と adapt はこの数のスレッドの1グループ、
        // histogram は1グループ(exposure_histogram_tile × exposure_histogram_tile ピクセル)が全区分を数える
        static const uint exposure_bins = 256;
        static const uint exposure_histogram_tile = 16;

        // 露出の決め方(exposure_constants::mode)
        static const uint exposure_automatic = 0;   // ヒストグラムから決める
        static const uint exposure_manual = 1;      // manual_ev100 を使う

        // ルート定数(b0)
        struct exposure_constants
        {
            uint  color;          // scene_color(Texture2D)
            uint  width;
            uint  height;
            uint  mode;           // exposure_automatic / exposure_manual
            float manual_ev100;
            float compensation;
            float delta_time;
            float speed_up;
            float speed_down;
            float min_ev100;
            float max_ev100;
            float low_percent;    // この割合より暗いピクセルは平均に入れない
            float high_percent;   // この割合より明るいピクセルは平均に入れない
            uint  reset;          // 1 なら前のフレームの状態を使わない(順応せずに目標の値にする)
        };
        NE_SHADER_SIZE( exposure_constants, 56 );
    }
}

#endif
