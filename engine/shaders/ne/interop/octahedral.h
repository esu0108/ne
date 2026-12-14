// 八面体の写像(単位の向き ↔ [-1, 1]² の正方形)。C++ とシェーダーが同じ定義を使う
// (ライトプローブのマップ: ne/interop/light_probes.h、GBuffer の法線と髪の向き: ne/gbuffer.hlsli の符号化)。
// z が負の半分は、正方形の角の三角形へ折り返す
#ifndef NE_INTEROP_OCTAHEDRAL_H
#define NE_INTEROP_OCTAHEDRAL_H

#include "ne/interop/types.h"

#ifdef __HLSL_VERSION
#define NE_OCT_FN
#else
#define NE_OCT_FN inline
#endif

namespace ne
{
    namespace shader
    {
#ifndef __HLSL_VERSION
        using glm::abs;
        using glm::normalize;
#endif

        // 0 は正の側
        NE_OCT_FN float oct_sign( float v )
        {
            return v >= 0.0f ? 1.0f : -1.0f;
        }

        // 向き(正規化していなくてよい)→ 八面体の座標([-1, 1]²)
        NE_OCT_FN float2 oct_encode( float3 n )
        {
            const float l1 = abs( n.x ) + abs( n.y ) + abs( n.z );
            float2 p = float2( n.x / l1, n.y / l1 );
            if( n.z < 0.0f )
            {
                p = float2( ( 1.0f - abs( p.y ) ) * oct_sign( p.x ), ( 1.0f - abs( p.x ) ) * oct_sign( p.y ) );
            }
            return p;
        }

        // 八面体の座標 → 向き(正規化)
        NE_OCT_FN float3 oct_decode( float2 p )
        {
            float3 n = float3( p.x, p.y, 1.0f - abs( p.x ) - abs( p.y ) );
            if( n.z < 0.0f )
            {
                const float2 q = float2( n.x, n.y );
                n.x = ( 1.0f - abs( q.y ) ) * oct_sign( q.x );
                n.y = ( 1.0f - abs( q.x ) ) * oct_sign( q.y );
            }
            return normalize( n );
        }
    }
}

#undef NE_OCT_FN

#endif
