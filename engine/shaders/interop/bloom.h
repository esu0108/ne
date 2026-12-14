// bloom.hlsl と ne.bloom(features/bloom.cpp)が共有する定義
#ifndef NE_INTEROP_BLOOM_H
#define NE_INTEROP_BLOOM_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        static const uint bloom_group_size = 8;   // 8x8 ピクセル

        // ルート定数(b0)
        struct bloom_constants
        {
            uint  source;   // 縮小: 1 つ上の段(最初は scene_color)/ 拡大: 1 つ下の拡大の段
            uint  addend;   // 拡大: 同じ大きさの縮小の段
            uint  width;    // 書き込む先の大きさ
            uint  height;
            uint  karis;    // 縮小: 1 なら Karis 平均
            float radius;   // 拡大: テントフィルタの半径(読む段のテクセル単位)
            float scale;    // 拡大: 結果に掛ける値(最後の段で段数の平均にする)
        };
        NE_SHADER_SIZE( bloom_constants, 28 );
    }
}

#endif
