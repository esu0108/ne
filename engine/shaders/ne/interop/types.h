// C++ と HLSL の両方が読むヘッダーの前置き(.h は両方が読む、.hlsli は HLSL だけが読む)。
//
// 共有する定義は namespace ne { namespace shader { ... } } に書く(HLSL は入れ子の名前空間を1つずつ書く必要がある)。
// C++ はこのヘッダーが用意する uint / float3 / float4x4 などの別名で、HLSL と同じ字面のまま読める。
//
// 並びの規則(ルート定数・定数バッファの詰め方と C++ の並びを一致させるため):
// - float3 / uint3 の後には必ず4バイトの値を置く(16 バイトの境界をまたがない)。
// - float2 / uint2 は8バイトの境界に、float4 / float4x4 は16バイトの境界に置く。
// - 構造体ごとに NE_SHADER_SIZE で大きさを確認する(C++ だけで確認する。HLSL には static_assert が無い)。
// - メンバーの既定値は書けない(HLSL の制約)。C++ では指定子付きの初期化で値を書く。
// - 行列は float4x4(列優先)か affine_rows(行優先の 3x4)。HLSL の row_major などの修飾子は直接書かない。
#ifndef NE_INTEROP_TYPES_H
#define NE_INTEROP_TYPES_H

#ifdef __HLSL_VERSION

#define NE_SHADER_SIZE( type, bytes )

namespace ne
{
    namespace shader
    {
        typedef row_major float3x4 affine_rows;   // アフィン変換(4x4 の上3行を行ごとに。mul( m, float4( p, 1 ) ))
    }
}

#else

#include "ne/core/math.h"   // GLM と math::affine_rows

#include <cstdint>

namespace ne
{
    namespace shader
    {
        using uint = std::uint32_t;
        using uint2 = glm::uvec2;
        using uint3 = glm::uvec3;
        using uint4 = glm::uvec4;
        using float2 = glm::vec2;
        using float3 = glm::vec3;
        using float4 = glm::vec4;
        using float4x4 = glm::mat4;               // 列優先(HLSL の既定と同じ)
        using affine_rows = math::affine_rows;    // math::to_affine_rows() で作る
    }
}

#define NE_SHADER_SIZE( type, bytes ) \
    static_assert( sizeof( type ) == ( bytes ), #type " の大きさがシェーダーの定義と合いません" )

#endif

namespace ne
{
    namespace shader
    {
        static const uint invalid_index = 0xFFFFFFFFu;   // 無効なバインドレス番号(rhi::invalid_bindless_index)
    }
}

#endif
