// ne.forward: 常駐描画シーンのインスタンスを GPU 駆動で 1 パスで描き、ピクセルシェーダーで光を求めて scene_color に書く
// (深度のプリパスも GBuffer も無い、いちばん簡単な描き方)。
// - 光: 平行光源 1 つ(カスケードシャドウ。無ければ影なし)、環境光(IBL か半球の色)、自己発光。点光源・ライトプローブ・AO(GTAO)は使わない
// - 光の計算は ne/lighting.hlsli(ne.lighting と同じ見え方)。表面の値は ne_material_surface()
// - アルファで抜く組と LOD の切り替え中の組は forward_clip_ps でピクセルを捨てる(ほかは捨てない forward_ps。早い深度テストが効く)
// - 背景: 最後に全画面の三角形を、深度が遠方(reversed-Z の 0)のままのピクセルにだけ描く(背景の環境があるときだけ)
// - MSAA(ne.forward の msaa): 見本ごとに描いた後、forward_resolve_ps で見本の数 1 にする。色は明るさで重みを付けた平均
//   (forward_resolve.hlsl)

#include "ne/gpu_scene.hlsli"
#include "ne/lighting.hlsli"
#include "ne/material.hlsli"
#include "ne/view.hlsli"

#include "interop/forward.h"

ConstantBuffer<ne::shader::draw_constants> g_draw : register( b0, space0 );
ConstantBuffer<ne::shader::forward_frame> g_frame : register( b1, space0 );

struct vs_output
{
    float4 position : SV_Position;
    float3 world    : POSITION0;
    float3 normal   : NORMAL0;
    float4 tangent  : TANGENT0;   // w は従法線の向き
    float2 uv       : TEXCOORD0;
    float4 current_clip  : MOTION0;   // ジッターなしのこのフレームと前のフレームのクリップ空間の位置
    float4 previous_clip : MOTION1;
    nointerpolation float fade : FADE0;   // LOD の切り替え中: 0〜1 なら入ってくる LOD の割合、-2〜-1 なら出ていく LOD(-1 - 割合)。普通は 1
};

struct ps_output
{
    float4 color  : SV_Target0;   // scene_color
    float2 motion : SV_Target1;   // motion_vectors
};

vs_output forward_vs( uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID )
{
    const ne::shader::draw_group group = ne_load_draw_group( g_buffers[ g_draw.groups ], g_draw.draw_id );
    const uint instance_index = ne_resolve_instance( g_draw, group, instance_id );
    const ne::shader::instance instance = ne_load_instance( g_buffers[ g_draw.instances ], instance_index );

    const ne_vertex vertex = ne_load_vertex( group, ne_load_instance_deform( g_draw, instance_index ), vertex_id );
    const ne::shader::vertex_attributes v = vertex.attributes;

    const float4 world = float4( ne_transform_point( instance, vertex.position ), 1.0f );
    const float3 previous_world = ne_previous_world_position( g_draw, instance_index, instance, vertex.previous_position );

    vs_output output;
    output.position = mul( ne_view.view_projection, world );
    output.world = world.xyz;
    output.current_clip = mul( ne_view.unjittered_view_projection, world );
    output.previous_clip = mul( ne_view.previous_view_projection, float4( previous_world, 1.0f ) );
    output.normal = ne_transform_direction( instance, v.normal );
    output.tangent = float4( ne_transform_direction( instance, v.tangent.xyz ), v.tangent.w );
    output.uv = v.uv;
    bool fade_in;
    const float fade = ne_resolve_fade( g_draw, group, instance_id, fade_in );
    output.fade = fade_in ? fade : -1.0f - fade;   // -fade だと割合 0 のとき -0 になり、入ってくる LOD と見分けられない
    return output;
}

ps_output shade( vs_output input, bool front_face )
{
    const ne::shader::draw_group group = ne_load_draw_group( g_buffers[ g_draw.groups ], g_draw.draw_id );
    // 裏面(両面のマテリアル)は法線と接線の向きを反転する
    const float side = front_face ? 1.0f : -1.0f;
    const ne_surface s = ne_material_surface( group, input.normal * side, float4( input.tangent.xyz * side, input.tangent.w ), input.uv );

    float3 color = s.emissive;
    if( s.shading_model != ne_shading_model_unlit )
    {
        const float3 v = normalize( ne_view.camera_position - input.world );
        const float view_depth = dot( input.world - ne_view.camera_position, ne_view.camera_forward );
        color += ne_directional_light( s, v, input.world, view_depth, g_frame.light_direction, g_frame.light_illuminance, g_frame.shadow_cascades,
                                       g_frame.shadow_map );

        const ne::shader::environment_light e = ne_read_environment( g_frame.environment );
        const ne_irradiance_pair irradiance = ne_ambient_irradiance_pair( e, s.normal, ne_needs_back_irradiance( s ) );
        color += ne_environment_ambient( s, v, irradiance.front, irradiance.back, e ) * s.ao;   // AO はマテリアルのものだけ
    }

    ps_output output;
    output.color = float4( color, 1.0f );
    output.motion = ne_clip_to_uv( input.current_clip ) - ne_clip_to_uv( input.previous_clip );
    return output;
}

// 不透明・両面の組(ピクセルを捨てない)
ps_output forward_ps( vs_output input, bool front_face : SV_IsFrontFace )
{
    return shade( input, front_face );
}

// アルファで抜く組と LOD の切り替え中の組: 入ってくる LOD は「ノイズ < 割合」、出ていく LOD は残りのピクセルだけを描き、アルファで抜く
// (切り替え中でない組の fade は 1 なので、ディザでは捨てない)
ps_output forward_clip_ps( vs_output input, bool front_face : SV_IsFrontFace )
{
    const float noise = ne_interleaved_gradient_noise( floor( input.position.xy ), ne_view.frame_index );
    const bool keep = input.fade >= 0.0f ? noise < input.fade : noise >= -1.0f - input.fade;
    if( !keep )
    {
        discard;
    }
    const ne::shader::draw_group group = ne_load_draw_group( g_buffers[ g_draw.groups ], g_draw.draw_id );
    ne_material_alpha_test( group, input.uv );
    return shade( input, front_face );
}
