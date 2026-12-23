// ne.ui: 後ろをぼかす(CSS の backdrop-filter)。描く先のうち要素の下になる範囲を縮小し、縦横に分けてガウス関数でぼかす。
//   ui_backdrop_down_cs: 1 辺を 1・2・4 分の 1 にする(範囲の中の平均)。最初は描く先から、続きは前の結果から読む
//   ui_backdrop_blur_cs: 縦か横のぼかし。範囲の外は端で折り返す
// 色はどれも、UI を混ぜるのと同じ sRGB の値(CSS と同じ)。組み立ては src/ui/ui_backdrop.cpp、ぼかした色は ui.hlsl が描く。

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"

#include "interop/ui_backdrop.h"

ConstantBuffer<ne::shader::ui_backdrop_down_constants> g_down : register( b0, space0 );
ConstantBuffer<ne::shader::ui_backdrop_blur_constants> g_blur : register( b0, space0 );

RWTexture2D<float4> g_out : register( u0, space0 );

float3 read_source( float2 pixel )
{
    const float2 uv = ( g_down.origin + clamp( pixel, 0.5f, g_down.size - 0.5f ) ) * g_down.texel_size;
    float3 color = 0.0f;
    if( g_down.source != ne::shader::invalid_index )
    {
        color = g_textures[ g_down.source ].SampleLevel( g_linear_clamp, uv, 0.0f ).rgb;
    }
    if( g_down.encoding == ne::shader::ui_backdrop_encoded )
    {
        return color;
    }
    if( g_down.encoding == ne::shader::ui_backdrop_linear )
    {
        return ne_linear_to_srgb( saturate( color ) );
    }
    const float4 ui = g_textures[ g_down.overlay ].SampleLevel( g_linear_clamp, uv, 0.0f );
    return ne_linear_to_srgb( clamp( color, 0.0f, g_down.maximum ) * g_down.scale ) * ( 1.0f - ui.a ) + ui.rgb;   // NaN も 0 になる
}

[numthreads( ne::shader::ui_backdrop_group_size, ne::shader::ui_backdrop_group_size, 1 )]
void ui_backdrop_down_cs( uint3 id : SV_DispatchThreadID )
{
    if( any( id.xy >= g_down.texels ) )
    {
        return;
    }
    // 2 ピクセルの間を読むと 2x2 の平均になる: 1/2 は 1 点、1/4 は 4 点で、覆うピクセルの平均
    const float2 center = ( float2( id.xy ) + 0.5f ) * float( g_down.factor );
    float3 color = 0.0f;
    if( g_down.factor < 4 )
    {
        color = read_source( center );
    }
    else
    {
        color = ( read_source( center + float2( -1.0f, -1.0f ) ) + read_source( center + float2( 1.0f, -1.0f ) ) +
                  read_source( center + float2( -1.0f, 1.0f ) ) + read_source( center + float2( 1.0f, 1.0f ) ) ) * 0.25f;
    }
    g_out[ id.xy ] = float4( color, 1.0f );
}

// ぼかす向きに offset だけ離れた色
float3 blur_sample( float2 center, float offset )
{
    const float2 size = float2( g_blur.texels );
    const float2 at = g_blur.vertical != 0 ? float2( center.x, ne::shader::ui_backdrop_mirror( center.y + offset, size.y ) )
                                           : float2( ne::shader::ui_backdrop_mirror( center.x + offset, size.x ), center.y );
    return g_textures[ g_blur.source ].SampleLevel( g_linear_clamp, at * g_blur.texel_size, 0.0f ).rgb;
}

[numthreads( ne::shader::ui_backdrop_group_size, ne::shader::ui_backdrop_group_size, 1 )]
void ui_backdrop_blur_cs( uint3 id : SV_DispatchThreadID )
{
    if( any( id.xy >= g_blur.texels ) )
    {
        return;
    }
    const float2 center = float2( id.xy ) + 0.5f;
    const float k = -0.5f / ( g_blur.sigma * g_blur.sigma );
    const int radius = int( ceil( 3.0f * g_blur.sigma ) );
    float3 sum = blur_sample( center, 0.0f );
    float total = 1.0f;
    // 隣り合う 2 ピクセルを、重みの比の位置で 1 度に読む
    for( int i = 1; i <= radius; i += 2 )
    {
        const float near_weight = exp( k * float( i * i ) );
        const float far_weight = exp( k * float( ( i + 1 ) * ( i + 1 ) ) );
        const float weight = near_weight + far_weight;
        const float offset = float( i ) + far_weight / weight;
        sum += ( blur_sample( center, -offset ) + blur_sample( center, offset ) ) * weight;
        total += 2.0f * weight;
    }
    g_out[ id.xy ] = float4( sum / total, 1.0f );
}
