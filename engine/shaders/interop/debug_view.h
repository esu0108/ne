// debug_view.hlsl と ne.debug.*(features/debug_view.cpp)が共有する定義
#ifndef NE_INTEROP_DEBUG_VIEW_H
#define NE_INTEROP_DEBUG_VIEW_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        static const uint debug_group_size = 8;   // 8x8 ピクセル

        // ルート定数(b0)
        struct debug_constants
        {
            uint source;
            uint width;
            uint height;
        };
        NE_SHADER_SIZE( debug_constants, 12 );

        // ne.debug.reflections の表示(reflections_debug_constants::mode)
        static const uint reflections_debug_final = 0;          // specular_reflection: 放射輝度 × 重み
        static const uint reflections_debug_weight = 1;         // specular_reflection の重み(白黒)
        static const uint reflections_debug_raw = 2;            // reflection_trace: ノイズ除去の前
        static const uint reflections_debug_temporal = 3;       // reflection_temporal: 時間方向の後
        static const uint reflections_debug_hit_distance = 4;   // reflection_trace の当たった距離(近い青 → 遠い赤)
        static const uint reflections_debug_history = 5;        // reflection_temporal の履歴の長さ(白黒)
        static const uint reflections_debug_source = 6;         // reflection_source: 画面内は緑、DXR は橙、空は灰色

        // ルート定数(b0)。ne.debug.reflections
        struct reflections_debug_constants
        {
            uint  source;
            uint  width;
            uint  height;
            uint  mode;
            float max_distance;    // hit_distance: これで一番赤い
            float history_limit;   // history: これで白
        };
        NE_SHADER_SIZE( reflections_debug_constants, 24 );
    }
}

#endif
