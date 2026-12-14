// ne.pick: 調べる画素だけを 1×1 にコピーした射影で常駐描画シーンを描き、一番手前のインスタンスのスロットを書く(深度は深度のターゲット)。
// 形は GBuffer と同じ読み方(スキン・ブレンドシェイプで変形した後)。スロットは float で書く(2^24 まで正確)

#include "ne/gpu_scene.hlsli"

#include "interop/pick.h"

ConstantBuffer<ne::shader::draw_constants> g_draw : register( b0, space0 );
ConstantBuffer<ne::shader::pick_frame> g_frame : register( b1, space0 );

struct vs_output
{
    float4 position : SV_Position;
    nointerpolation uint instance : INSTANCE0;
};

vs_output pick_vs( uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID )
{
    const ne::shader::draw_group group = ne_load_draw_group( g_buffers[ g_draw.groups ], g_draw.draw_id );
    const uint instance_index = ne_resolve_instance( g_draw, group, instance_id );
    const ne::shader::instance instance = ne_load_instance( g_buffers[ g_draw.instances ], instance_index );
    const float3 p = ne_load_vertex_position( group, ne_load_instance_deform( g_draw, instance_index ), vertex_id );

    vs_output output;
    output.position = mul( g_frame.view_projection, float4( ne_transform_point( instance, p ), 1.0f ) );
    output.instance = instance_index;
    return output;
}

float pick_ps( vs_output input ) : SV_Target0
{
    return float( input.instance + 1 );
}
