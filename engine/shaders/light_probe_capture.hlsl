// ne.light_probes のキャプチャ: プローブの位置(格子の点 + 再配置のずれ)からキューブの 1 面に、静的な物を GBuffer と同じ表面で描く。
// 色は light_probe_shading.hlsli(太陽の影はベイク専用の影のマップ。3x3 の PCF)。
// 裏面は黒でアルファ 0(壁や床の中のプローブを light_probe_project.hlsl が見分ける)。何も描かれていない所は射影で空にする。

#include "ne/common.hlsli"
#include "ne/material.hlsli"
#include "ne/shadow_pcf.hlsli"

#include "light_probe_shading.hlsli"

#include "interop/light_probes.h"

ConstantBuffer<ne::shader::draw_constants> g_draw : register( b0, space0 );
ConstantBuffer<ne::shader::light_probe_capture_frame> g_frame : register( b1, space0 );

struct vs_output
{
    float4 position : SV_Position;
    float3 world    : POSITION0;
    float3 normal   : NORMAL0;
    float4 tangent  : TANGENT0;
    float2 uv       : TEXCOORD0;
    nointerpolation float3 probe : POSITION1;   // プローブの位置(ずれ込み)
};

// ベイク専用の影のマップ(影の外は光が当たる)。1 が光が当たる
float bake_shadow( float3 position, float3 normal )
{
    if( g_frame.shadow_map == ne::shader::invalid_index )
    {
        return 1.0f;
    }
    const float3 p = position + normal * g_frame.shadow_normal_offset;
    const float4 clip = mul( g_frame.shadow_view_projection, float4( p, 1.0f ) );
    const float2 uv = ne_ndc_to_uv( clip.xy );   // 正射影なので w は 1
    if( any( uv < 0.0f ) || any( uv > 1.0f ) || clip.z > 1.0f )
    {
        return 1.0f;
    }
    return ne_shadow_pcf( g_textures[ g_frame.shadow_map ], uv, clip.z, g_frame.shadow_texel );
}

float3 capture_position()
{
    return g_frame.probe_position + ne_load_probe_state( g_buffers[ g_frame.lighting.light_probes ], g_frame.probe ).xyz;
}

vs_output light_probe_capture_vs( uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID )
{
    const ne::shader::draw_group group = ne_load_draw_group( g_buffers[ g_draw.groups ], g_draw.draw_id );
    const uint instance_index = ne_resolve_instance( g_draw, group, instance_id );
    const ne::shader::instance instance = ne_load_instance( g_buffers[ g_draw.instances ], instance_index );
    const ne_vertex vertex = ne_load_vertex( group, ne_load_instance_deform( g_draw, instance_index ), vertex_id );

    vs_output output;
    output.world = ne_transform_point( instance, vertex.position );
    output.probe = capture_position();
    output.position = mul( g_frame.view_projection, float4( output.world - output.probe, 1.0f ) );
    output.normal = ne_transform_direction( instance, vertex.attributes.normal );
    output.tangent = float4( ne_transform_direction( instance, vertex.attributes.tangent.xyz ), vertex.attributes.tangent.w );
    output.uv = vertex.attributes.uv;
    return output;
}

float4 light_probe_capture_ps( vs_output input, bool front_face : SV_IsFrontFace ) : SV_Target0
{
    if( !front_face )
    {
        return float4( 0.0f, 0.0f, 0.0f, 0.0f );
    }
    const ne::shader::draw_group group = ne_load_draw_group( g_buffers[ g_draw.groups ], g_draw.draw_id );
    const ne_surface s = ne_material_surface( group, input.normal, input.tangent, input.uv );
    const float3 position = input.world;
    const float3 v = normalize( input.probe - position );

    float3 direct = bake_sun_light( g_frame.lighting, s, v );
    if( any( direct > 0.0f ) )
    {
        direct *= bake_shadow( position, s.normal );
    }
    return float4( direct + light_probe_indirect( g_frame.lighting, s, position, v ), 1.0f );
}
