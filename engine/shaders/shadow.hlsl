// 影を落とすインスタンスを、シャドウマップ(深度のみ)へ描く(平行光源・点光源とスポットライト・ライトプローブのベイクの影)。
// 不透明の物は頂点シェーダーだけ(ne.shadow.vs)。アルファで抜く物は ne.shadow_mask.vs / .ps でベースカラーのアルファを見て捨てる。
// 平行光源は、光源の手前の遮蔽物を深度クリップを切って [0, 1] に押し込む(パンケーキ。パイプラインの設定)。

#include "ne/gpu_scene.hlsli"
#include "ne/material.hlsli"

#include "interop/shadow.h"

ConstantBuffer<ne::shader::draw_constants> g_draw : register( b0, space0 );
ConstantBuffer<ne::shader::shadow_frame> g_frame : register( b1, space0 );

float4 shadow_vs( uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID ) : SV_Position
{
    const ne::shader::draw_group group = ne_load_draw_group( g_buffers[ g_draw.groups ], g_draw.draw_id );
    const uint instance_index = ne_resolve_instance( g_draw, group, instance_id );
    const ne::shader::instance instance = ne_load_instance( g_buffers[ g_draw.instances ], instance_index );
    const float3 p = ne_load_vertex_position( group, ne_load_instance_deform( g_draw, instance_index ), vertex_id );
    return mul( g_frame.view_projection, float4( ne_transform_point( instance, p ), 1.0f ) );
}

struct mask_output
{
    float4 position : SV_Position;
    float2 uv       : TEXCOORD0;
};

mask_output shadow_mask_vs( uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID )
{
    const ne::shader::draw_group group = ne_load_draw_group( g_buffers[ g_draw.groups ], g_draw.draw_id );
    const uint instance_index = ne_resolve_instance( g_draw, group, instance_id );
    const ne::shader::instance instance = ne_load_instance( g_buffers[ g_draw.instances ], instance_index );
    const ne_vertex vertex = ne_load_vertex( group, ne_load_instance_deform( g_draw, instance_index ), vertex_id );
    mask_output output;
    output.position = mul( g_frame.view_projection, float4( ne_transform_point( instance, vertex.position ), 1.0f ) );
    output.uv = vertex.attributes.uv;
    return output;
}

void shadow_mask_ps( mask_output input )
{
    ne_material_alpha_test( ne_load_draw_group( g_buffers[ g_draw.groups ], g_draw.draw_id ), input.uv );
}
