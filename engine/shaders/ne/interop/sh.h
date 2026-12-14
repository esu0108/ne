// 球面調和関数(SH)の 3 バンド(9 係数)。C++ とシェーダーが同じ定義を使う(環境光のディフューズ、ライトプローブ)。
//
// 実数の基底(単位の向き (x, y, z))。並びは
//   Y00, Y1-1, Y10, Y11, Y2-2, Y2-1, Y20, Y21, Y22
// 値 = Σ 係数[ i ] × Y_i( 向き )。環境光は 照度 ÷ π の係数を持つ(ディフューズ = albedo × max( 0, 値( N ) ))
#ifndef NE_INTEROP_SH_H
#define NE_INTEROP_SH_H

#include "ne/interop/types.h"

#ifdef __HLSL_VERSION
#define NE_SH_FN
#else
#define NE_SH_FN inline
#endif

namespace ne
{
    namespace shader
    {
        static const uint sh9_count = 9;

        struct sh9_basis
        {
            float value[ sh9_count ];
        };

        // 単位の向き n での 9 個の基底の値
        NE_SH_FN sh9_basis sh9_basis_at( float3 n )
        {
            sh9_basis b;
            b.value[ 0 ] = 0.282095f;
            b.value[ 1 ] = 0.488603f * n.y;
            b.value[ 2 ] = 0.488603f * n.z;
            b.value[ 3 ] = 0.488603f * n.x;
            b.value[ 4 ] = 1.092548f * n.x * n.y;
            b.value[ 5 ] = 1.092548f * n.y * n.z;
            b.value[ 6 ] = 0.315392f * ( 3.0f * n.z * n.z - 1.0f );
            b.value[ 7 ] = 1.092548f * n.x * n.z;
            b.value[ 8 ] = 0.546274f * ( n.x * n.x - n.y * n.y );
            return b;
        }
    }
}

#undef NE_SH_FN

#endif
