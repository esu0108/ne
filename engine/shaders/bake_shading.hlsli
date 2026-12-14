// ベイク(ライトプローブ・ライトマップ)で当たった面が返す太陽の光(影は呼ぶ側が調べる: キャプチャは影のマップ、レイは影のレイ)
#ifndef NE_BAKE_SHADING_HLSLI
#define NE_BAKE_SHADING_HLSLI

#include "ne/brdf.hlsli"

#include "interop/bake_lighting.h"

// 太陽の光(影なし)。面が太陽を向いていなければ 0(影を調べなくてよい)
float3 bake_sun_light( ne::shader::bake_lighting lighting, ne_surface s, float3 v )
{
    if( dot( s.normal, lighting.light_direction ) >= 0.0f )
    {
        return float3( 0.0f, 0.0f, 0.0f );
    }
    return ne_evaluate_light( s, v, -lighting.light_direction, lighting.light_illuminance ) +
           ne_evaluate_transmission( s, v, -lighting.light_direction, lighting.light_illuminance );
}

#endif
