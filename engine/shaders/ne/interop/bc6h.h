// BC6H(符号なし。rhi::format::bc6h_ufloat)に圧縮する色の、有効な範囲。C++ とシェーダーが同じ定義を使う
// (シェーダーの ne/bc6h_encode.hlsli が圧縮の前に通す。ライトマップのベイクと環境マップのクック)。
// 符号なしの BC6H が表せるのは 0 〜 65504(half の最大の有限値)。負・NaN・+∞・65504 より大きい値をそのまま渡すと、
// 端点の量子化があふれてブロック全体が壊れる。
#ifndef NE_INTEROP_BC6H_H
#define NE_INTEROP_BC6H_H

#include "ne/interop/types.h"

#ifdef __HLSL_VERSION
#define NE_BC6H_FN
#else
#include <algorithm>
#include <cmath>
#define NE_BC6H_FN inline
#endif

namespace ne
{
    namespace shader
    {
        static const float bc6h_max_value = 65504.0f;

        // 1 つの成分を 0 〜 bc6h_max_value に収める。負と NaN は 0、大きすぎる値(+∞ も)は bc6h_max_value。
        // NaN は比べる式に任せず isnan() で調べる(DXC は浮動小数の比較に fast を付けるので、NaN が無いものとして扱われうる)
        NE_BC6H_FN float bc6h_input_channel( float v )
        {
#ifdef __HLSL_VERSION
            return select( isnan( v ), 0.0f, clamp( v, 0.0f, bc6h_max_value ) );
#else
            return std::isnan( v ) ? 0.0f : std::clamp( v, 0.0f, bc6h_max_value );
#endif
        }

        NE_BC6H_FN float3 bc6h_input( float3 c )
        {
            return float3( bc6h_input_channel( c.x ), bc6h_input_channel( c.y ), bc6h_input_channel( c.z ) );
        }
    }
}

#undef NE_BC6H_FN

#endif
