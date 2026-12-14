// pick.hlsl と ne.pick(features/pick.cpp)が共有する定義
#ifndef NE_INTEROP_PICK_H
#define NE_INTEROP_PICK_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        // 描くパスの定数(b1)。ルート定数(b0)は draw_constants(ne/interop/draw.h)
        struct pick_frame
        {
            float4x4 view_projection;   // ワールド → 調べる画素を 1×1 にコピーしたクリップ空間(ジッター無し)
        };
        NE_SHADER_SIZE( pick_frame, 64 );

        // 読み出すパスのルート定数(b0)。1×1 の描く先を読み、結果の buffer の index 番目(8 バイト)に書く
        struct pick_resolve_constants
        {
            uint id_texture;      // R32_FLOAT: インスタンスのスロット + 1(何も無ければ 0)
            uint depth_texture;   // D32(R32_FLOAT で読む)
            uint index;
            uint padding;
        };
        NE_SHADER_SIZE( pick_resolve_constants, 16 );
    }
}

#endif
