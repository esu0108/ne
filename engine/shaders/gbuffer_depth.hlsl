// ne.gbuffer の深度のプリパス: 深度だけを書く(GBuffer は後で深度が等しいピクセルだけを描く)。
// 不透明の普通の組はピクセルシェーダー無し。アルファで抜く組と LOD の切り替え中の組だけ、ここでピクセルを捨てる

#include "ne/common.hlsli"
#include "ne/gpu_scene.hlsli"
#include "ne/material.hlsli"
#include "ne/view.hlsli"

#include "gbuffer_position.hlsli"

ConstantBuffer<ne::shader::draw_constants> g_draw : register( b0, space0 );

struct depth_output
{
    float4 position : SV_Position;
    float2 uv       : TEXCOORD0;
    nointerpolation float fade : FADE0;   // LOD の切り替え中: 0〜1 なら入ってくる LOD の割合、-2〜-1 なら出ていく LOD(-1 - 割合)。普通は 1
};

depth_output gbuffer_depth_vs( uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID )
{
    const ne::shader::draw_group group = ne_load_draw_group( g_buffers[ g_draw.groups ], g_draw.draw_id );
    const uint instance_index = ne_resolve_instance( g_draw, group, instance_id );
    const ne::shader::instance instance = ne_load_instance( g_buffers[ g_draw.instances ], instance_index );
    const ne_vertex vertex = ne_load_vertex( group, ne_load_instance_deform( g_draw, instance_index ), vertex_id );

    depth_output output;
    output.position = gbuffer_clip_position( ne_view.view_projection, instance, vertex.position );
    output.uv = vertex.attributes.uv;
    bool fade_in;
    const float fade = ne_resolve_fade( g_draw, group, instance_id, fade_in );
    output.fade = fade_in ? fade : -1.0f - fade;   // -fade だと割合 0 のとき -0 になり、入ってくる LOD と見分けられない
    return output;
}

// アルファで抜く組(ne.gbuffer_depth_mask.ps)。不透明の組はピクセルシェーダー無しで描く
void gbuffer_depth_mask_ps( depth_output input )
{
    const ne::shader::draw_group group = ne_load_draw_group( g_buffers[ g_draw.groups ], g_draw.draw_id );
    ne_material_alpha_test( group, input.uv );
}

// LOD の切り替え中の組(ne.gbuffer_depth_fade.ps): 入ってくる LOD は「ノイズ < 割合」、出ていく LOD は残りのピクセルだけを描く
// (2 つの LOD で互いに補い、隙間も重なりもない)。ノイズはフレームごとにずらすので、TAA が混ぜて滑らかに切り替わる。
// アルファで抜く組もここで抜く
void gbuffer_depth_fade_ps( depth_output input )
{
    const float noise = ne_interleaved_gradient_noise( floor( input.position.xy ), ne_view.frame_index );
    const bool keep = input.fade >= 0.0f ? noise < input.fade : noise >= -1.0f - input.fade;
    if( !keep )
    {
        discard;
    }
    gbuffer_depth_mask_ps( input );
}

