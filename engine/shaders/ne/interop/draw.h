// GPU 駆動描画のルート定数(b0 の先頭)。C++ は indirect_renderer と、描画グループを描く機能が使う。
#ifndef NE_INTEROP_DRAW_H
#define NE_INTEROP_DRAW_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        // draw_id は ExecuteIndirect がコマンドごとに書き換える
        struct draw_constants
        {
            uint draw_id;             // 描画グループの番号
            uint instances;           // instance の配列
            uint visible;             // 可視リスト(u32 のインスタンス番号)
            uint groups;              // draw_group の配列
            uint instance_meshes;     // インスタンスのメッシュ番号とフラグ(ne_instance_flags)
            uint previous_worlds;     // 前のフレームのワールド行列(affine_rows の配列。モーションベクトル用)
            uint instance_deforms;      // インスタンスごとの変形済みの頂点(instance_deform の配列。無ければ invalid_index)
            uint visible_offset;        // 可視リストの中の、この視点の先頭(まとめてカリングした視点ごとに違う。1 つなら 0)
        };
        NE_SHADER_SIZE( draw_constants, 32 );
    }
}

#endif
