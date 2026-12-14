// ne.bloom: Call of Duty: Advanced Warfare の方式(Jimenez 2014)のブルーム。閾値は使わない。
//   bloom_downsample_cs: 13 タップの縮小(最初の段は、明るい点のちらつきを抑える Karis 平均)
//   bloom_upsample_cs:   3x3 のテントフィルタで拡大し、同じ大きさの縮小の段と足す

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"

#include "interop/bloom.h"

ConstantBuffer<ne::shader::bloom_constants> g_bloom : register( b0, space0 );

RWTexture2D<float4> g_out : register( u0, space0 );

float3 bloom_sample( Texture2D source, float2 uv )
{
    return max( source.SampleLevel( g_linear_clamp, uv, 0.0f ).rgb, 0.0f );   // NaN や負の値を混ぜない
}

[numthreads( ne::shader::bloom_group_size, ne::shader::bloom_group_size, 1 )]
void bloom_downsample_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_bloom.width || id.y >= g_bloom.height )
    {
        return;
    }
    Texture2D source = g_textures[ g_bloom.source ];
    uint source_width, source_height;
    source.GetDimensions( source_width, source_height );
    const float2 texel = 1.0f / float2( source_width, source_height );
    const float2 uv = ( float2( id.xy ) + 0.5f ) / float2( g_bloom.width, g_bloom.height );

    const float3 a = bloom_sample( source, uv + texel * float2( -2, -2 ) );
    const float3 b = bloom_sample( source, uv + texel * float2( 0, -2 ) );
    const float3 c = bloom_sample( source, uv + texel * float2( 2, -2 ) );
    const float3 d = bloom_sample( source, uv + texel * float2( -2, 0 ) );
    const float3 e = bloom_sample( source, uv );
    const float3 f = bloom_sample( source, uv + texel * float2( 2, 0 ) );
    const float3 g = bloom_sample( source, uv + texel * float2( -2, 2 ) );
    const float3 h = bloom_sample( source, uv + texel * float2( 0, 2 ) );
    const float3 i = bloom_sample( source, uv + texel * float2( 2, 2 ) );
    const float3 j = bloom_sample( source, uv + texel * float2( -1, -1 ) );
    const float3 k = bloom_sample( source, uv + texel * float2( 1, -1 ) );
    const float3 l = bloom_sample( source, uv + texel * float2( -1, 1 ) );
    const float3 m = bloom_sample( source, uv + texel * float2( 1, 1 ) );

    float3 result;
    if( g_bloom.karis != 0 )
    {
        // 5 つの 2x2 の組を、それぞれの明るさで重み付けして平均する
        const float3 g0 = ( j + k + l + m ) * 0.25f;
        const float3 g1 = ( a + b + d + e ) * 0.25f;
        const float3 g2 = ( b + c + e + f ) * 0.25f;
        const float3 g3 = ( d + e + g + h ) * 0.25f;
        const float3 g4 = ( e + f + h + i ) * 0.25f;
        const float w0 = 0.5f / ( 1.0f + ne_luminance( g0 ) );
        const float w1 = 0.125f / ( 1.0f + ne_luminance( g1 ) );
        const float w2 = 0.125f / ( 1.0f + ne_luminance( g2 ) );
        const float w3 = 0.125f / ( 1.0f + ne_luminance( g3 ) );
        const float w4 = 0.125f / ( 1.0f + ne_luminance( g4 ) );
        result = ( g0 * w0 + g1 * w1 + g2 * w2 + g3 * w3 + g4 * w4 ) / ( w0 + w1 + w2 + w3 + w4 );
    }
    else
    {
        result = e * 0.125f + ( a + c + g + i ) * 0.03125f + ( b + d + f + h ) * 0.0625f + ( j + k + l + m ) * 0.125f;
    }
    g_out[ id.xy ] = float4( result, 1.0f );
}

[numthreads( ne::shader::bloom_group_size, ne::shader::bloom_group_size, 1 )]
void bloom_upsample_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_bloom.width || id.y >= g_bloom.height )
    {
        return;
    }
    Texture2D source = g_textures[ g_bloom.source ];
    uint source_width, source_height;
    source.GetDimensions( source_width, source_height );
    const float2 r = g_bloom.radius / float2( source_width, source_height );
    const float2 uv = ( float2( id.xy ) + 0.5f ) / float2( g_bloom.width, g_bloom.height );

    float3 sum = bloom_sample( source, uv ) * 4.0f;
    sum += ( bloom_sample( source, uv + float2( -r.x, 0 ) ) + bloom_sample( source, uv + float2( r.x, 0 ) ) +
             bloom_sample( source, uv + float2( 0, -r.y ) ) + bloom_sample( source, uv + float2( 0, r.y ) ) ) * 2.0f;
    sum += bloom_sample( source, uv + float2( -r.x, -r.y ) ) + bloom_sample( source, uv + float2( r.x, -r.y ) ) +
           bloom_sample( source, uv + float2( -r.x, r.y ) ) + bloom_sample( source, uv + float2( r.x, r.y ) );
    const float3 upsampled = sum / 16.0f;
    const float3 addend = g_textures[ g_bloom.addend ].Load( int3( id.xy, 0 ) ).rgb;
    g_out[ id.xy ] = float4( ( upsampled + addend ) * g_bloom.scale, 1.0f );
}
