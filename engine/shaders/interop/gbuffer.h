// gbuffer.hlsl と ne.gbuffer(features/gbuffer.cpp)が共有する定義
#ifndef NE_INTEROP_GBUFFER_H
#define NE_INTEROP_GBUFFER_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        // フレームの定数(b1)。ルート定数(b0)は draw_constants(ne/interop/draw.h)、行列などはビューの定数(b2。ne/interop/view.h)
        struct gbuffer_frame
        {
            uint     show_lod;                   // 1 なら基本色を LOD の段の色にする(デバッグ)
            uint     instance_lightmaps;         // instance_lightmap の表(gpu_scene)
            uint     lightmap_pages;             // ページごとの色と向きのテクスチャ(uint2)。invalid_index ならライトマップを使わない
            uint     lightmap_page_count;
        };
        NE_SHADER_SIZE( gbuffer_frame, 16 );
    }
}

#endif
