// UI のグラデーション(CSS の linear-gradient・radial-gradient・conic-gradient)で、点の位置から色の並びの中の位置を求める計算。
// C++ とシェーダーが同じ定義を使う(C++ はテストと、色の位置を決めるときに)。
//
// 色は並びの始めから順に lerp( 今の色, 次の色, blend() ) と重ねて求める。境目が 1 ピクセルより急なら(同じ位置に 2 色を書いた縞など)、
// 1 ピクセルの幅で混ぜるので、斜めや丸い境目もぎざぎざにならない。
#ifndef NE_INTEROP_UI_GRADIENT_H
#define NE_INTEROP_UI_GRADIENT_H

#include "ne/interop/types.h"

#ifdef __HLSL_VERSION
#define NE_GRADIENT_FN
#else
#define NE_GRADIENT_FN inline
#endif

namespace ne
{
    namespace shader
    {
        namespace gradient
        {
#ifndef __HLSL_VERSION
            using glm::clamp;
            using glm::dot;
            using glm::floor;
            using glm::length;
            using glm::max;
            using glm::sqrt;
            using std::atan2;
#endif

            // 形(ui_primitive::color2 の 16〜23 bit)
            static const uint shape_linear = 0;   // geometry = 始点 xy、終点 xy
            static const uint shape_radial = 1;   // geometry = 中心 xy、横と縦の半径
            static const uint shape_conic = 2;    // geometry = 中心 xy、始まりの向き(1 周を 1 とする。0 は上、時計回り)、0

            // 並びの中の位置(x)と、1 ピクセル進んだときの変わり方の大きさ(y)
            NE_GRADIENT_FN float2 parameter( uint shape, float2 pixel, float4 geometry )
            {
                const float2 from = float2( pixel.x - geometry.x, pixel.y - geometry.y );
                if( shape == shape_linear )
                {
                    const float2 axis = float2( geometry.z - geometry.x, geometry.w - geometry.y );
                    const float squared = max( dot( axis, axis ), 1e-6f );
                    return float2( dot( from, axis ) / squared, 1.0f / sqrt( squared ) );
                }
                if( shape == shape_radial )
                {
                    const float2 q = float2( from.x / geometry.z, from.y / geometry.w );
                    const float t = length( q );
                    const float rate = t > 1e-4f ? length( float2( q.x / geometry.z, q.y / geometry.w ) ) / t : max( 1.0f / geometry.z, 1.0f / geometry.w );
                    return float2( t, rate );
                }
                const float turn = 6.28318530718f;
                const float angle = atan2( from.x, -from.y ) / turn - geometry.z;
                return float2( angle - floor( angle ), 1.0f / ( turn * max( length( from ), 1e-3f ) ) );
            }

            // 位置 before の色から after の色への混ぜ方(0〜1)。width は 1 ピクセル分の幅
            NE_GRADIENT_FN float blend( float t, float before, float after, float width )
            {
                return clamp( ( t - ( before + after ) * 0.5f ) / max( after - before, width ) + 0.5f, 0.0f, 1.0f );
            }

            // first から period ごとに繰り返す
            NE_GRADIENT_FN float wrap( float t, float first, float period )
            {
                return t - floor( ( t - first ) / period ) * period;
            }
        }
    }
}

#endif
