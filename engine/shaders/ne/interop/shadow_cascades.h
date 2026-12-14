// スロット shadow_cascades のバッファ(平行光源のカスケードの行列と分割)。
// C++ は render::to_gpu()(ne/render/shadow_cascades.h)が作り、シェーダーは ne/shadow.hlsli で読む。
#ifndef NE_INTEROP_SHADOW_CASCADES_H
#define NE_INTEROP_SHADOW_CASCADES_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        static const uint max_shadow_cascades = 4;

        struct shadow_header
        {
            uint  count;
            float blend_ratio;     // 区間の終わりのこの割合を次のカスケードと混ぜる
            float normal_offset;   // テクセル単位
            float distance;        // 影の距離(最後のカスケードの終わり)
        };
        NE_SHADER_SIZE( shadow_header, 16 );

        struct shadow_cascade
        {
            float4x4 view_projection;   // ワールド → シャドウマップのクリップ空間(reversed-Z の正射影)
            float    split_far;         // カメラの前方向の距離での区間
            float    texel_size;        // ワールドの長さでの1テクセル
            float    split_near;
            float    padding;
        };
        NE_SHADER_SIZE( shadow_cascade, 80 );

        // バッファ全体。シェーダーは見出しとカスケードを別々に読む
        struct shadow_cascades
        {
            shadow_header  header;
            shadow_cascade cascades[ max_shadow_cascades ];
        };
        NE_SHADER_SIZE( shadow_cascades, 16 + 80 * max_shadow_cascades );
    }
}

#endif
