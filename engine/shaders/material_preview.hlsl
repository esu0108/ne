// ne.material_preview: マテリアルの確認の球(半径 1、原点)を描き、ピクセルシェーダーで光を求めて scene_color に書く(エディタのマテリアルのタブ)。
// - 球は頂点番号から作る(緯線 material_preview_rings × 経線 material_preview_segments の四角形を 2 つの三角形に。メッシュは要らない)。
//   UV は経度が u(0〜1)、緯度が v(上の極が 0)。接線は経度が増える向き
// - 表面は ne_material_surface_of()、光は ne/lighting.hlsli(ne.forward と同じ見え方)。平行光源 1 つ(影なし)・環境光・自己発光
// - 片面のマテリアルは裏面(内側)を捨てる。アルファで抜くマテリアルはアルファで抜く(抜いた穴から内側が見える。両面なら内側も描く)

#include "ne/lighting.hlsli"
#include "ne/material.hlsli"
#include "ne/view.hlsli"

#include "interop/material_preview.h"

ConstantBuffer<ne::shader::material_preview_frame> g_frame : register( b1, space0 );

struct vs_output
{
    float4 position : SV_Position;
    float3 world    : POSITION0;   // 球の上の点(= 外向きの法線)
    float4 tangent  : TANGENT0;
    float2 uv       : TEXCOORD0;
};

vs_output material_preview_vs( uint vertex_id : SV_VertexID )
{
    // 四角形の 6 つの角(経線の番号 + x、緯線の番号 + y)
    static const uint2 corners[ 6 ] = { uint2( 0, 0 ), uint2( 0, 1 ), uint2( 1, 0 ), uint2( 1, 0 ), uint2( 0, 1 ), uint2( 1, 1 ) };
    const uint quad = vertex_id / 6;
    const uint2 cell = uint2( quad % ne::shader::material_preview_segments, quad / ne::shader::material_preview_segments ) + corners[ vertex_id % 6 ];
    const float2 uv = float2( cell ) / float2( ne::shader::material_preview_segments, ne::shader::material_preview_rings );

    const float theta = uv.y * ne_pi;          // 上の極からの角度
    const float phi = uv.x * 2.0f * ne_pi;     // 経度
    const float3 p = float3( sin( theta ) * sin( phi ), cos( theta ), sin( theta ) * cos( phi ) );

    vs_output output;
    output.position = mul( ne_view.view_projection, float4( p, 1.0f ) );
    output.world = p;
    output.tangent = float4( cos( phi ), 0.0f, -sin( phi ), 1.0f );
    output.uv = uv;
    return output;
}

float4 material_preview_ps( vs_output input ) : SV_Target0
{
    const float3 v = normalize( ne_view.camera_position - input.world );
    const float3 normal = normalize( input.world );
    const bool front = dot( normal, v ) >= 0.0f;   // 外側から見ている(カメラは球の外)
    const bool double_sided = ( g_frame.flags & ne::shader::draw_group_flag_double_sided ) != 0;
    if( !front && !double_sided )
    {
        discard;
    }
    if( ( g_frame.flags & ne::shader::draw_group_flag_alpha_mask ) != 0 )
    {
        ne_material_alpha_test_of( g_frame.surface, input.uv );
    }
    // 内側は法線と接線を反転する(両面のマテリアル)
    const float side = front ? 1.0f : -1.0f;
    const ne_surface s = ne_material_surface_of( g_frame.surface, normal * side, float4( input.tangent.xyz * side, input.tangent.w ), input.uv,
                                                 ddx( input.uv ), ddy( input.uv ) );

    return float4( ne_preview_lighting( s, v, input.world, g_frame.light_direction, g_frame.light_illuminance, g_frame.environment ), 1.0f );
}
