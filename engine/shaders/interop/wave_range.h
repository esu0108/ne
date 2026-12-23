// 水面の波の表(terrain_wave。波長の長い順)のうち、ある場所のピクセルで計算が要る範囲。C++ とシェーダーが同じ定義を使う。
//
// 表の両端の波は、1 つずつ計算しなくても結果が決まっている:
// - 前: その場所で育っていない長い波(強さ 0)。飛ばす
// - 後ろ: 育ちきっていて(強さ 1)、ピクセルより細かい波(terrain_water::wave_fade() が 0。形には出ない)。反射の粗さに回す分は terrain_wave::power_after で
//   まとめて足す
// ピクセルごとに 48 個を全部たどると、水面を描く時間の 4 割を占めた。
// find() に渡す型 Table が持つもの: float wave_length( uint i ): 前から i 番目の波の波長(メートル。i が大きいほど短い)
#ifndef NE_INTEROP_WAVE_RANGE_H
#define NE_INTEROP_WAVE_RANGE_H

#include "interop/terrain.h"

#ifdef __HLSL_VERSION
#define NE_WAVE_RANGE_FN
#else
#define NE_WAVE_RANGE_FN inline
#endif

namespace ne
{
    namespace shader
    {
        namespace wave_range
        {
#ifndef __HLSL_VERSION
            using std::max;
            using std::min;
#endif

            // 1 つずつ計算する波は first から tail の手前まで。tail から先は、育ちきっていて形に出ない波
            struct range
            {
                uint first;
                uint tail;
            };

            // 波長が length 以上の波(inclusive が false なら length より長い波)の数。表は長い順なので二分法で探す
            template <typename Table>
            NE_WAVE_RANGE_FN uint count_longer( Table table, uint count, float length, bool inclusive )
            {
                uint low = 0u;
                uint high = count;
                while( low < high )
                {
                    const uint middle = ( low + high ) / 2u;
                    const float at = table.wave_length( middle );
                    if( at > length || ( inclusive && at == length ) )
                    {
                        low = middle + 1u;
                    }
                    else
                    {
                        high = middle;
                    }
                }
                return low;
            }

            // wind・ripple・ripple_length は terrain_water::wave_grown() に渡すもの。footprint は 1 ピクセルの幅(メートル)
            template <typename Table>
            NE_WAVE_RANGE_FN range find( Table table, uint count, float wind, float ripple, float ripple_length, float footprint )
            {
                const float longest = max( wind, ripple > 0.0f ? ripple_length : 0.0f );
                range r;
                r.first = count_longer( table, count, terrain_water_grown_limit * longest, true );
                r.tail = max( count_longer( table, count, min( wind, terrain_water_shortest_pixels * footprint ), false ), r.first );
                return r;
            }
        }
    }
}

#endif
