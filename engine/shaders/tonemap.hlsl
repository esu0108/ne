// ne.tonemap: scene_color(線形 HDR)にブルームを混ぜ、露出を掛け、トーンマッピングする。
// 結果は表示用の線形な値(Rec.709 / sRGB の原色)。SDR は 0〜1、HDR10 は 1 = 紙の白で peak まで(AgX の代わりに Neutral を伸ばす)。
// 符号化は出力変換(SDR は ne.output、HDR10 は ne.compose)が行う。
//   AgX: Troy Sobotka の AgX(最小構成の近似。Benjamin Wrensch による多項式の近似)
//   PBR Neutral: Khronos PBR Neutral(基本色をできるだけ変えない)

#include "ne/bindless.hlsli"

#include "ne/interop/exposure_state.h"

#include "interop/tonemap.h"

ConstantBuffer<ne::shader::tonemap_constants> g_tonemap : register( b0, space0 );

RWTexture2D<float4> g_out : register( u0, space0 );

float3 agx_contrast( float3 x )
{
    const float3 x2 = x * x;
    const float3 x4 = x2 * x2;
    return 15.5f * x4 * x2 - 40.14f * x4 * x + 31.96f * x4 - 6.868f * x2 * x + 0.4298f * x2 + 0.1191f * x - 0.00232f;
}

float3 agx( float3 color )
{
    // 行ベクトル × 行列(GLSL の列優先の mat3 と同じ並び)
    const float3x3 inset = float3x3( 0.842479062253094f, 0.0423282422610123f, 0.0423756549057051f,
                                     0.0784335999999992f, 0.878468636469772f, 0.0784336f,
                                     0.0792237451477643f, 0.0791661274605434f, 0.879142973793104f );
    const float3x3 outset = float3x3( 1.19687900512017f, -0.0528968517574562f, -0.0529716355144438f,
                                      -0.0980208811401368f, 1.15190312990417f, -0.0980434501171241f,
                                      -0.0990297440797205f, -0.0989611768448433f, 1.15107367264116f );
    const float min_ev = -12.47393f;
    const float max_ev = 4.026069f;
    float3 v = mul( max( color, 1e-10f ), inset );
    v = clamp( log2( v ), min_ev, max_ev );
    v = ( v - min_ev ) / ( max_ev - min_ev );
    v = agx_contrast( v );
    v = mul( v, outset );
    return pow( saturate( v ), 2.2f );   // AgX の表示用の値 → 線形
}

// peak: 出せる最大(SDR は 1。HDR10 では 1 = 紙の白で、それより上まで伸ばす。1 のとき元の式と同じ)
float3 pbr_neutral( float3 color, float peak_out )
{
    const float start_compression = 0.8f * peak_out - 0.04f;
    const float desaturation = 0.15f;
    const float x = min( color.r, min( color.g, color.b ) );
    const float offset = x < 0.08f ? x - 6.25f * x * x : 0.04f;
    color -= offset;
    const float peak = max( color.r, max( color.g, color.b ) );
    if( peak < start_compression )
    {
        return color;
    }
    const float d = peak_out - start_compression;
    const float new_peak = peak_out - d * d / ( peak + d - start_compression );
    color *= new_peak / peak;
    const float g = 1.0f - 1.0f / ( desaturation * ( peak - new_peak ) / peak_out + 1.0f );
    return lerp( color, new_peak.xxx, g );
}

[numthreads( ne::shader::tonemap_group_size, ne::shader::tonemap_group_size, 1 )]
void tonemap_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_tonemap.width || id.y >= g_tonemap.height )
    {
        return;
    }
    float3 color = max( g_textures[ g_tonemap.color ].Load( int3( id.xy, 0 ) ).rgb, 0.0f );
    if( g_tonemap.bloom != ne::shader::invalid_index )
    {
        const float2 uv = ( float2( id.xy ) + 0.5f ) / float2( g_tonemap.width, g_tonemap.height );
        const float3 bloom = g_textures[ g_tonemap.bloom ].SampleLevel( g_linear_clamp, uv, 0.0f ).rgb;
        color = lerp( color, bloom, g_tonemap.bloom_strength );
    }
    if( g_tonemap.exposure != ne::shader::invalid_index )
    {
        color *= g_buffers[ g_tonemap.exposure ].Load<ne::shader::exposure_state>( 0 ).multiplier;
    }

    float3 result;
    switch( g_tonemap.op )
    {
    case ne::shader::tonemap_agx: result = agx( color ); break;
    case ne::shader::tonemap_neutral: result = pbr_neutral( color, g_tonemap.peak ); break;
    default: result = clamp( color, 0.0f, g_tonemap.peak ); break;   // tonemap_none
    }
    g_out[ id.xy ] = float4( result, 1.0f );
}
