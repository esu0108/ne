// outline_mask.hlsl / outline_flood.hlsl / outline_composite.hlsl と ne.outline(features/outline.cpp)が共有する定義。
// マスクとずれのテクスチャは、選んだ物が写る画面の長方形(線の太さの分だけ広げたもの)の大きさで、左上が origin
#ifndef NE_INTEROP_OUTLINE_H
#define NE_INTEROP_OUTLINE_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        static const uint outline_group_size = 8;   // compute のパス(8x8 ピクセル)
        static const uint max_outline_width = 32;   // 線の太さの上限(ピクセル)
        // 近い縁までのずれ(seeds)が無いことを表す値(|x| がこれ以上)。R16_FLOAT で正確に表せる大きさ
        static const float outline_no_seed = 16384.0f;

        // マスクを描くパスの定数(b1)。ルート定数(b0)は draw_constants(ne/interop/draw.h)、近い面はビューの定数(b2。ne/interop/view.h)
        struct outline_mask_frame
        {
            float4x4 view_projection;   // ジッター無しの射影に、長方形を描く先いっぱいにコピーする行列(math::crop_matrix)を掛けたもの
            uint     depth;             // scene_depth(物の陰の部分を見分ける。画面のピクセル = マスクのピクセル + origin)
            uint     origin_x;
            uint     origin_y;
        };
        NE_SHADER_SIZE( outline_mask_frame, 76 );

        // ずれを求めるパス(種を置く・伝える)のルート定数(b0)
        struct outline_flood_constants
        {
            uint mask;     // R16G16_FLOAT(MSAA を resolve したもの): r = 選んだ物が覆う見本の割合、g = 覆って物の陰になっていない見本の割合
            uint seeds;    // R16G16_FLOAT: 一番近い「選んだ物のピクセル」までのずれ(ピクセル。無ければ outline_no_seed)。種を置くパスは使わない
            uint width;    // 長方形の大きさ
            uint height;
            uint step;     // ジャンプフラッドの飛ばす幅(ピクセル。種を置くパスは使わない)
        };
        NE_SHADER_SIZE( outline_flood_constants, 20 );

        // 重ねるパス(scene_color に premultiplied alpha で描く。描く範囲は長方形だけ)のルート定数(b0)
        struct outline_composite_constants
        {
            uint   mask;
            uint   seeds;
            uint   origin_x;
            uint   origin_y;
            float  line_width;       // 線の太さ(ピクセル)
            float  hidden_opacity;   // 物の陰の部分の濃さ(0〜1)
            float  fill_opacity;     // 選んだ物の中を塗る濃さ(0〜1)
            uint   padding0;
            float3 line_color;       // 線の色(線形)
            uint   padding1;
        };
        NE_SHADER_SIZE( outline_composite_constants, 48 );
    }
}

#endif
