// light_clusters.hlsl と ne.light_clusters / ne.debug.light_clusters(features/light_clusters.cpp、features/debug_view.cpp)が共有する定義。
// スロット light_clusters のバッファの並びは ne/interop/light_clusters.h
#ifndef NE_INTEROP_LIGHT_CLUSTER_PASS_H
#define NE_INTEROP_LIGHT_CLUSTER_PASS_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        // クラスタ分けのルート定数(b0)。u0 がスロット light_clusters のバッファ。射影の倍率はビューの定数(b2。
        // view_constants::projection_scale。ビュー空間の x = NDC の x × 距離 / projection_scale.x)
        struct light_cull_constants
        {
            float last_far;       // 最後の段の遠い側の距離(遠い面より先も入れる)
        };
        NE_SHADER_SIZE( light_cull_constants, 4 );

        static const uint light_cluster_debug_group_size = 8;

        // ne.debug.light_clusters のルート定数(b0)。u0 に書く
        struct light_cluster_debug_constants
        {
            uint  clusters;    // スロット light_clusters
            uint  depth;       // scene_depth
            uint  color_in;    // scene_color
            uint  width;
            uint  height;
            float full_count;  // この数で一番濃い色
        };
        NE_SHADER_SIZE( light_cluster_debug_constants, 24 );
    }
}

#endif
