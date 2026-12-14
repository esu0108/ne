// ne.outline の 1 段目: 選んだインスタンスだけのマスク(続きは outline_flood.hlsl → outline_composite.hlsl)。
// カリング(選んだインスタンスだけ)の結果を間接描画で描くので、LOD の段はメインのパスと同じ。描く先は選んだ物の写る長方形の大きさの
// MSAA のテクスチャ(resolve して、後のパスが覆う見本の割合を読む)。
// GBuffer と同じ頂点の読み方なので、スキン・ブレンドシェイプで変形した後の形になる。覆った見本の r に 1、g に「物の陰になって
// いなければ 1」を書く(max で描く。表と裏の面が重なっても 1 のまま。見える面が 1 つでもあれば見える)

#include "ne/gpu_scene.hlsli"
#include "ne/scene_depth.hlsli"
#include "ne/view.hlsli"

#include "interop/outline.h"

ConstantBuffer<ne::shader::draw_constants> g_draw : register( b0, space0 );
ConstantBuffer<ne::shader::outline_mask_frame> g_frame : register( b1, space0 );

struct vs_output
{
    float4 position : SV_Position;
};

vs_output outline_mask_vs( uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID )
{
    const ne::shader::draw_group group = ne_load_draw_group( g_buffers[ g_draw.groups ], g_draw.draw_id );
    const uint instance_index = ne_resolve_instance( g_draw, group, instance_id );
    const ne::shader::instance instance = ne_load_instance( g_buffers[ g_draw.instances ], instance_index );
    const float3 p = ne_load_vertex_position( group, ne_load_instance_deform( g_draw, instance_index ), vertex_id );

    vs_output output;
    output.position = mul( g_frame.view_projection, float4( ne_transform_point( instance, p ), 1.0f ) );
    return output;
}

float2 outline_mask_ps( vs_output input ) : SV_Target0
{
    const float distance = ne_view.near_plane / max( input.position.z, 1.0e-7f );
    const int2 pixel = int2( input.position.xy ) + int2( g_frame.origin_x, g_frame.origin_y );   // 画面のピクセル
    const bool hidden = ne_behind_scene( g_frame.depth, ne_view.near_plane, pixel, distance );
    return float2( 1.0f, hidden ? 0.0f : 1.0f );
}
