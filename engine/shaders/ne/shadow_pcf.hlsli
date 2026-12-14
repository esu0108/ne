// シャドウマップの 3x3 の PCF(比較サンプラーの双線形と合わせて 4x4 テクセル相当)。1 が光が当たる。
// 平行光源のカスケード(ne/shadow.hlsli。テクスチャ配列)、点光源・スポットライトのアトラス(ne/local_shadows.hlsli)、
// ライトプローブのベイクの影のマップ(light_probe_capture.hlsl)が使う
#ifndef NE_SHADOW_PCF_HLSLI
#define NE_SHADOW_PCF_HLSLI

#include "ne/bindless.hlsli"

// uv の周りを texel(UV の 1 テクセル)おきに 3x3 で比べる。depth は比べる深度
float ne_shadow_pcf( Texture2D map, float2 uv, float depth, float texel )
{
    float sum = 0.0f;
    [unroll] for( int y = -1; y <= 1; ++y )
    {
        [unroll] for( int x = -1; x <= 1; ++x )
        {
            sum += map.SampleCmpLevelZero( g_shadow_compare, uv + float2( x, y ) * texel, depth );
        }
    }
    return sum * ( 1.0f / 9.0f );
}

// テクスチャ配列の slice を読むバージョン
float ne_shadow_pcf( Texture2DArray map, float2 uv, uint slice, float depth, float texel )
{
    float sum = 0.0f;
    [unroll] for( int y = -1; y <= 1; ++y )
    {
        [unroll] for( int x = -1; x <= 1; ++x )
        {
            sum += map.SampleCmpLevelZero( g_shadow_compare, float3( uv + float2( x, y ) * texel, slice ), depth );
        }
    }
    return sum * ( 1.0f / 9.0f );
}

#endif
