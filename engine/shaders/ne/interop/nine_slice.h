// 画像の枠(9 分割。CSS の border-image)で、1 つの軸の位置に対応する画像の座標。C++ とシェーダーが同じ定義を使う。
//
// 枠の両端(low・high の太さ)には画像の両端(source_low・source_high)を貼り、間には画像の真ん中を伸ばすか並べる。
// 縦と横で別々に求めれば、角・辺・真ん中の 9 つの部分がまとめて決まる。1 つの図形で描くので、回しても部分の境目に線が出ない。
// 部分の境目では、画像の補間で隣の部分の色が混ざらないように、端から半分の点より内側だけを読む(伸ばすと、混ざった 1 点が広いにじみになる)。
#ifndef NE_INTEROP_NINE_SLICE_H
#define NE_INTEROP_NINE_SLICE_H

#include "ne/interop/types.h"

#ifdef __HLSL_VERSION
#define NE_NINE_SLICE_FN
#else
#define NE_NINE_SLICE_FN inline
#endif

namespace ne
{
    namespace shader
    {
        namespace nine_slice
        {
#ifndef __HLSL_VERSION
            using glm::clamp;
            using glm::floor;
            using glm::max;
            using glm::min;
#endif

            struct axis
            {
                float size;          // 枠の大きさ(ピクセル)
                float low;           // 始まりの側の太さ(ピクセル)
                float high;          // 終わりの側の太さ
                float source_low;    // 始まりの側に貼る画像の幅(画像の大きさを 1 とする)
                float source_high;
                float tiles;         // 間に並べる枚数(0 なら 1 枚を伸ばす)
                float texel;         // 画像の 1 点の幅(画像の大きさを 1 とする)
            };

            // x(枠の始まりからのピクセル)に貼る画像の座標(0〜1)と、x が 1 進んだときの座標の増え方
            NE_NINE_SLICE_FN float2 sample_at( axis a, float position )
            {
                const float x = clamp( position, 0.0f, a.size );
                if( x < a.low )
                {
                    const float rate = a.source_low / a.low;
                    return float2( min( x * rate, a.source_low - min( a.texel, a.source_low ) * 0.5f ), rate );
                }
                if( x > a.size - a.high )
                {
                    const float rate = a.source_high / a.high;
                    return float2( 1.0f - min( ( a.size - x ) * rate, a.source_high - min( a.texel, a.source_high ) * 0.5f ), rate );
                }
                const float room = max( a.size - a.low - a.high, 1e-4f );
                const float source = max( 1.0f - a.source_low - a.source_high, 0.0f );
                const float edge = min( a.texel, source ) * 0.5f;
                const float t = ( x - a.low ) / room;
                if( a.tiles <= 0.0f )
                {
                    return float2( a.source_low + clamp( t * source, edge, source - edge ), source / room );
                }
                // 真ん中を中心に並べる(枚数が整数なら、両端がちょうど 1 枚の境目になるように始まりから)
                const bool whole = a.tiles == floor( a.tiles );
                const float n = t * a.tiles + ( whole ? 0.0f : 0.5f - a.tiles * 0.5f );
                return float2( a.source_low + clamp( ( n - floor( n ) ) * source, edge, source - edge ), source * a.tiles / room );
            }
        }
    }
}

#endif
