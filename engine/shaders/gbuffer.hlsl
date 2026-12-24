// ne.gbuffer: 常駐描画シーンのインスタンスを GPU 駆動で描き、GBuffer を書く。
// マテリアルから表面の値を取り出すのは ne/material.hlsli の ne_material_surface()。
//
// 先に深度のプリパス(gbuffer_depth.hlsl)が深度だけを書き、ここでは深度が等しいピクセルだけを描く。
// ピクセルを捨てる(アルファで抜く、LOD の切り替えのディザ)のはプリパスだけで、ここのピクセルシェーダーは捨てない
// (捨てたピクセルは深度が等しくないので描かれない)
//
// ライトマップ(ne/render/lightmaps.h): 割り当て(instance_lightmaps)とメッシュのライトマップの UV があり、ライトマップを読み終わって
// いれば、間接光のディフューズ(ライトマップの照度 ÷ π × ディフューズの色 × AO)を自己発光と一緒に scene_color に書き、ne_gbuffer_flag_lightmap を立てる

#include "ne/gpu_scene.hlsli"
#include "ne/brdf.hlsli"
#include "ne/gbuffer.hlsli"
#include "ne/material.hlsli"
#include "ne/view.hlsli"

#include "gbuffer_position.hlsli"

#include "interop/gbuffer.h"

ConstantBuffer<ne::shader::draw_constants> g_draw : register( b0, space0 );
ConstantBuffer<ne::shader::gbuffer_frame> g_frame : register( b1, space0 );

struct vs_output
{
    float4 position : SV_Position;
    float3 normal   : NORMAL0;
    float4 tangent  : TANGENT0;   // w は従法線の向き
    float2 uv       : TEXCOORD0;
    float4 current_clip  : MOTION0;   // ジッターなしのこのフレームと前のフレームのクリップ空間の位置
    float4 previous_clip : MOTION1;
    float2 lightmap_uv : TEXCOORD1;                // ページの UV
    nointerpolation uint instance_flags : FLAGS0;
    nointerpolation uint lightmap_page : LIGHTMAP0;   // invalid_index ならライトマップなし
};

// インスタンスのライトマップのページ(使えなければ invalid_index)と、頂点のページの UV
uint lightmap_page_of( uint instance_index, uint vertex_id, out float2 uv )
{
    uv = float2( 0.0f, 0.0f );
    if( g_frame.lightmap_pages == ne::shader::invalid_index )
    {
        return ne::shader::invalid_index;
    }
    const ne::shader::instance_lightmap lightmap = g_buffers[ g_frame.instance_lightmaps ].Load<ne::shader::instance_lightmap>(
        instance_index * sizeof( ne::shader::instance_lightmap ) );
    if( lightmap.page >= g_frame.lightmap_page_count || lightmap.uvs == ne::shader::invalid_index )
    {
        return ne::shader::invalid_index;
    }
    uv = asfloat( g_buffers[ lightmap.uvs ].Load2( vertex_id * 8 ) ) * lightmap.scale_offset.xy + lightmap.scale_offset.zw;
    return lightmap.page;
}

// ライトマップの照度 ÷ π(向き付き。法線 n で偏らせる。ベイクした法線なら色のまま)
float3 lightmap_irradiance( uint page, float2 uv, float3 n )
{
    const uint2 textures = g_buffers[ g_frame.lightmap_pages ].Load2( page * 8 );
    const float3 color = g_textures[ NonUniformResourceIndex( textures.x ) ].SampleLevel( g_linear_clamp, uv, 0.0f ).rgb;
    const float4 direction = g_textures[ NonUniformResourceIndex( textures.y ) ].SampleLevel( g_linear_clamp, uv, 0.0f );
    const float half_lambert = 0.5f * dot( n, direction.xyz * 2.0f - 1.0f ) + 0.5f;
    return color * half_lambert / max( direction.w, 1e-4f );
}

struct ps_output
{
    ne_gbuffer_output gbuffer;   // SV_Target0〜4
    float2 motion : SV_Target5;  // motion_vectors
};

vs_output gbuffer_vs( uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID )
{
    const ne::shader::draw_group group = ne_load_draw_group( g_buffers[ g_draw.groups ], g_draw.draw_id );
    const uint instance_index = ne_resolve_instance( g_draw, group, instance_id );
    const ne::shader::instance instance = ne_load_instance( g_buffers[ g_draw.instances ], instance_index );

    const ne_vertex vertex = ne_load_vertex( group, ne_load_instance_deform( g_draw, instance_index ), vertex_id );
    const ne::shader::vertex_attributes v = vertex.attributes;

    const float4 world = float4( ne_transform_point( instance, vertex.position ), 1.0f );
    const float3 previous_world = ne_previous_world_position( g_draw, instance_index, instance, vertex.previous_position );

    vs_output output;
    output.position = gbuffer_clip_position( ne_view.view_projection, instance, vertex.position );
    output.current_clip = mul( ne_view.unjittered_view_projection, world );
    output.previous_clip = mul( ne_view.previous_view_projection, float4( previous_world, 1.0f ) );
    output.normal = ne_transform_direction( instance, v.normal );
    output.tangent = float4( ne_transform_direction( instance, v.tangent.xyz ), v.tangent.w );
    output.uv = v.uv;
    output.instance_flags = ne_instance_flags( g_buffers[ g_draw.instance_meshes ].Load( instance_index * 4 ) );
    output.lightmap_page = lightmap_page_of( instance_index, vertex_id, output.lightmap_uv );
    return output;
}

ps_output gbuffer_ps( vs_output input, bool front_face : SV_IsFrontFace )
{
    const ne::shader::draw_group group = ne_load_draw_group( g_buffers[ g_draw.groups ], g_draw.draw_id );
    // 裏面(両面のマテリアル)は法線と接線の向きを反転する
    const float side = front_face ? 1.0f : -1.0f;
    ne_surface s = ne_material_surface( group, input.normal * side, float4( input.tangent.xyz * side, input.tangent.w ), input.uv );
    if( input.instance_flags & ne::shader::instance_flag_static )
    {
        s.flags |= ne_gbuffer_flag_static;
    }
    if( input.instance_flags & ne::shader::instance_flag_ground )
    {
        s.flags |= ne_gbuffer_flag_ground;
    }
    if( input.lightmap_page != ne::shader::invalid_index && s.shading_model != ne_shading_model_unlit )
    {
        s.emissive += ne_surface_diffuse( s ) * lightmap_irradiance( input.lightmap_page, input.lightmap_uv, s.normal ) * s.ao;
        s.flags |= ne_gbuffer_flag_lightmap;
    }
    if( g_frame.show_lod != 0 )
    {
        // LOD ごとの色: 白、緑、黄、橙、赤、紫、青、水色
        static const float3 colors[ 8 ] = { float3( 0.9f, 0.9f, 0.9f ), float3( 0.2f, 0.8f, 0.2f ), float3( 0.9f, 0.85f, 0.1f ), float3( 1.0f, 0.5f, 0.1f ),
                                            float3( 0.9f, 0.15f, 0.1f ), float3( 0.6f, 0.2f, 0.9f ), float3( 0.2f, 0.3f, 1.0f ), float3( 0.2f, 0.9f, 0.9f ) };
        s.base_color = colors[ min( group.lod, 7u ) ];
        s.metallic = 0.0f;
    }
    ps_output output;
    output.gbuffer = ne_encode_gbuffer( s );
    output.motion = ne_clip_to_uv( input.current_clip ) - ne_clip_to_uv( input.previous_clip );
    return output;
}
