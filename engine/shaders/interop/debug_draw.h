// debug_draw.hlsl と ne.debug_draw(features/debug_draw.cpp)が共有する定義
#ifndef NE_INTEROP_DEBUG_DRAW_H
#define NE_INTEROP_DEBUG_DRAW_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        // 線の頂点(scene::debug_vertex と同じ並び): 位置 float3、色 RGBA8(R が下位)、太さ float(物理ピクセル)。
        // 2 つで1本の線。1 本を画面の上の四角(三角形2つ = 6頂点)に広げて描く
        static const uint debug_vertex_size = 20;
        static const uint debug_vertices_per_line = 6;

        // ルート定数(b0)。行列・描く先の大きさ・近い面はビューの定数(b2。ne/interop/view.h。ジッターなしの行列を使う)
        struct debug_draw_constants
        {
            uint vertices;      // 頂点のバッファ(ByteAddressBuffer のバインドレス番号)
            uint depth;         // 比べる scene_depth(Texture2D のバインドレス番号。invalid_index なら比べない)
            uint first_line;    // この draw の最初の線の番号(SV_VertexID は draw の最初の頂点を含まないので、ここで渡す)
        };
        NE_SHADER_SIZE( debug_draw_constants, 12 );
    }
}

#endif
