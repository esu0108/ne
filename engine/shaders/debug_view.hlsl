// ne.debug.*: ブラックボードのスロットを scene_color に描いて確認するためのデバッグ表示

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"

#include "interop/debug_view.h"
#include "interop/reflections.h"

ConstantBuffer<ne::shader::debug_constants> g_debug : register( b0, space0 );

RWTexture2D<float4> g_out : register( u0, space0 );

// ambient_occlusion を灰色で表示する。出力変換が sRGB に符号化するので、画面の明るさが AO の値そのものになるよう線形に戻す
[numthreads( ne::shader::debug_group_size, ne::shader::debug_group_size, 1 )]
void debug_ambient_occlusion_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_debug.width || id.y >= g_debug.height )
    {
        return;
    }
    const float2 uv = ( float2( id.xy ) + 0.5f ) / float2( g_debug.width, g_debug.height );
    const float ao = g_textures[ g_debug.source ].SampleLevel( g_linear_clamp, uv, 0.0f ).r;
    const float linear_value = ne_srgb_to_linear( ao );
    g_out[ id.xy ] = float4( linear_value.xxx, 1.0f );
}

// motion_vectors の大きさを色で表示する(赤 = 横、緑 = 縦の移動量。16 ピクセルで最大。止まっている所は黒)
[numthreads( ne::shader::debug_group_size, ne::shader::debug_group_size, 1 )]
void debug_motion_vectors_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_debug.width || id.y >= g_debug.height )
    {
        return;
    }
    const float2 size = float2( g_debug.width, g_debug.height );
    const float2 uv = ( float2( id.xy ) + 0.5f ) / size;
    const float2 pixels = g_textures[ g_debug.source ].SampleLevel( g_point_clamp, uv, 0.0f ).rg * size;
    g_out[ id.xy ] = float4( saturate( abs( pixels ) / 16.0f ), 0.0f, 1.0f );
}

// ne.reflections の結果と途中を表示する(mode は interop/debug_view.h)。値の無い所は暗い青
ConstantBuffer<ne::shader::reflections_debug_constants> g_reflections_debug : register( b0, space0 );

[numthreads( ne::shader::debug_group_size, ne::shader::debug_group_size, 1 )]
void debug_reflections_cs( uint3 id : SV_DispatchThreadID )
{
    const ne::shader::reflections_debug_constants c = g_reflections_debug;
    if( id.x >= c.width || id.y >= c.height )
    {
        return;
    }
    const float2 uv = ( float2( id.xy ) + 0.5f ) / float2( c.width, c.height );
    const float4 v = g_textures[ c.source ].SampleLevel( g_point_clamp, uv, 0.0f );
    const float3 none = float3( 0.0f, 0.0f, 0.02f );
    float3 color = none;
    if( c.mode == ne::shader::reflections_debug_final )
    {
        color = lerp( none, v.rgb, v.a );
    }
    else if( c.mode == ne::shader::reflections_debug_weight )
    {
        color = v.aaa;
    }
    else if( c.mode == ne::shader::reflections_debug_source )
    {
        const uint found_by = uint( v.r * ne::shader::reflections_source_count + 0.5f );
        color = found_by == ne::shader::reflections_source_screen ? float3( 0.1f, 0.8f, 0.2f )
              : found_by == ne::shader::reflections_source_ray    ? float3( 1.0f, 0.5f, 0.1f )
              : found_by == ne::shader::reflections_source_sky    ? float3( 0.3f, 0.3f, 0.3f )
                                                                  : none;
    }
    else if( v.a > 0.0f )   // 途中のテクスチャ: a が 0 以下は値が無い
    {
        if( c.mode == ne::shader::reflections_debug_hit_distance )
        {
            const float t = sqrt( saturate( v.a / max( c.max_distance, 1e-3f ) ) );
            color = float3( t, 1.0f - abs( 2.0f * t - 1.0f ), 1.0f - t );
        }
        else if( c.mode == ne::shader::reflections_debug_history )
        {
            color = saturate( v.a / max( c.history_limit, 1.0f ) ).xxx;
        }
        else
        {
            color = v.rgb;   // raw / temporal
        }
    }
    g_out[ id.xy ] = float4( color, 1.0f );
}
