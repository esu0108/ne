// 地形(ne/terrain/render_features.h)。ノード(terrain_node)ごとに同じ格子を描き、頂点シェーダーが高さを読む(CDLOD)。
// - 格子: SV_VertexID から四角と角を求める(頂点バッファを使わない)。ノードは SV_InstanceID + first_node
// - 形を寄せる: 視点(lod_position)からの距離が LOD の範囲の終わりに近づくほど、奇数番目の頂点を偶数番目へ寄せて次の LOD の形にする
// - 法線はピクセルごとに高さから求める(遠くの粗い格子でも細かい起伏の陰影が出る。画面の 1 ピクセルの幅より細かくは見ない)
// - terrain_gbuffer_vs / ps: GBuffer に描き足す(ne.terrain)。terrain_shadow_vs: 影のカスケードへ深度だけ(ne.terrain_shadows)
// - 遠景の層(terrain_frame::hole): 穴の中の頂点を沈め、頂点が全部穴の中の三角形は描かない(terrain_common.hlsli)
// - 高さの読み方と頂点は terrain_common.hlsli(水面の terrain_water.hlsl と共有)、テクスチャのレイヤーは terrain_material.hlsli

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"
#include "ne/gbuffer.hlsli"
#include "ne/view.hlsli"

#include "interop/terrain.h"

ConstantBuffer<ne::shader::terrain_draw_constants> g_draw : register( b0, space0 );
ConstantBuffer<ne::shader::terrain_frame> g_frame : register( b1, space0 );

#define NE_TERRAIN_FRAME g_frame
#include "terrain_common.hlsli"
#include "terrain_ground.hlsli"
#include "terrain_material.hlsli"
#include "terrain_rock.hlsli"

// ---------------------------------------------------------------------------------------------
// GBuffer
// ---------------------------------------------------------------------------------------------

struct gbuffer_vs_output
{
    float4 position      : SV_Position;
    float3 world         : POSITION0;
    float4 current_clip  : MOTION0;   // ジッターなしのこのフレームと前のフレームのクリップ空間の位置
    float4 previous_clip : MOTION1;
    nointerpolation uint level : LEVEL0;
    float hole           : HOLE0;     // 遠景の層の穴の中の頂点は 1(三角形の全部の頂点が穴の中なら描かない)
};

gbuffer_vs_output terrain_gbuffer_vs( uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID )
{
    const float3 world = terrain_vertex( vertex_id, instance_id );
    gbuffer_vs_output output;
    output.position = mul( ne_view.view_projection, float4( world, 1.0f ) );
    output.world = world;
    output.current_clip = mul( ne_view.unjittered_view_projection, float4( world, 1.0f ) );
    output.previous_clip = mul( ne_view.previous_view_projection, float4( world, 1.0f ) );   // 地形は動かない
    output.level = terrain_load_node( instance_id ).level;
    output.hole = terrain_in_hole_interior( world.xz ) ? 1.0f : 0.0f;
    return output;
}

// 法線: 中心差分。差を取る幅は、サンプルの間隔と画面の 1 ピクセルの幅の大きいほう(遠くで細かい起伏がちらつかない)
float3 terrain_normal( float2 xz, float footprint )
{
    const float d = max( g_draw.spacing, footprint );
    const float dx = terrain_height( xz + float2( d, 0.0f ) ) - terrain_height( xz - float2( d, 0.0f ) );
    const float dz = terrain_height( xz + float2( 0.0f, d ) ) - terrain_height( xz - float2( 0.0f, d ) );
    return normalize( float3( -dx, 2.0f * d, -dz ) );
}

// マテリアルのレイヤーが無いときの見た目: 高さと傾きで砂・草・岩・雪の色を塗り分ける
float3 terrain_color( float3 world, float3 n )
{
    const float slope = 1.0f - n.y;
    float3 color = g_frame.grass_color;
    // 草の色を大きな模様で少し揺らす(一面の同じ色にならないように)
    const float variation = sin( world.x * 0.0123f + sin( world.z * 0.0071f ) * 2.0f ) * sin( world.z * 0.0157f + world.x * 0.0031f );
    color *= 1.0f + 0.18f * variation;
    // 海面の近くは砂
    const float beach = 1.0f - smoothstep( 1.0f, 4.0f, world.y - g_frame.sea_level );
    color = lerp( color, g_frame.sand_color, beach );
    // 急な所は岩
    color = lerp( color, g_frame.rock_color, smoothstep( g_frame.rock_slope - 0.05f, g_frame.rock_slope + 0.05f, slope ) );
    // 高くて平らな所は雪
    const float snow = smoothstep( g_frame.snow_height - 40.0f, g_frame.snow_height + 40.0f, world.y ) * ( 1.0f - smoothstep( 0.35f, 0.55f, slope ) );
    return lerp( color, g_frame.snow_color, snow );
}

struct gbuffer_ps_output
{
    ne_gbuffer_output gbuffer;     // SV_Target0〜4
    float2 motion : SV_Target5;    // motion_vectors
};

gbuffer_ps_output terrain_gbuffer_ps( gbuffer_vs_output input )
{
    if( input.hole > 0.999f )
    {
        discard;   // 内側の層が描く(穴の縁にかかる三角形は残す: 沈めた頂点へ下がるスカート)
    }
    const float3 dpdx = ddx( input.world );
    const float3 dpdy = ddy( input.world );
    const float footprint = length( abs( dpdx.xz ) + abs( dpdy.xz ) );   // fwidth( world.xz ) の長さ
    const float3 n = terrain_normal( input.world.xz, footprint );
    const float rule_slope = terrain_rule_slope( input.world.xz );   // 草・土・岩の塗り分けの傾き

    ne_surface s = ne_default_surface();
    if( g_frame.layer_count > 0 )
    {
        const terrain_surface m = terrain_material_surface( input.world, dpdx, dpdy, n, rule_slope );
        s.normal = m.normal;
        s.base_color = m.albedo;
        s.roughness = m.roughness;
        s.ao = m.ao;
        s.specular = m.specular;
    }
    else
    {
        s.normal = n;
        s.base_color = terrain_color( input.world, n );
        s.roughness = 0.9f;
        s.specular = 0.5f;
    }
    // 草の生える所は草の色(草の下の隙間と、草が消えた先がなじむ)
    const float4 meadow = terrain_meadow( input.world, rule_slope, 1.0f - n.y );
    s.base_color = lerp( s.base_color, meadow.rgb, meadow.a );
    s.specular = lerp( s.specular, 0.3f, meadow.a );
    s.roughness = lerp( s.roughness, 0.8f, meadow.a );
    s.normal = normalize( lerp( s.normal, n, meadow.a ) );   // 草の地面は下のレイヤー(岩など)のテクスチャの凹凸を消す
    s.base_color = terrain_apply_rock_look( s.base_color, input.world, n, 1.0f - meadow.a );
    terrain_apply_rock_detail( s.normal, s.base_color, s.ao, input.world, n, length( abs( dpdx ) + abs( dpdy ) ), 1.0f - meadow.a );   // 急な面は高さの向きの変化も数える
    s.base_color = terrain_apply_cover_far( s.base_color, input.world.xz, distance( input.world, ne_view.camera_position ) );
    s.base_color = terrain_apply_overlay( s.base_color, input.world, terrain_pixel_footprint( dpdx, dpdy ) );
    s.emissive = float3( 0.0f, 0.0f, 0.0f );
    s.flags |= ne_gbuffer_flag_static;
    if( g_frame.show_lod != 0 )
    {
        static const float3 colors[ 8 ] = { float3( 0.9f, 0.9f, 0.9f ), float3( 0.2f, 0.8f, 0.2f ), float3( 0.9f, 0.85f, 0.1f ), float3( 1.0f, 0.5f, 0.1f ),
                                            float3( 0.9f, 0.15f, 0.1f ), float3( 0.6f, 0.2f, 0.9f ), float3( 0.2f, 0.3f, 1.0f ), float3( 0.2f, 0.9f, 0.9f ) };
        s.base_color = colors[ input.level % 8u ];
    }

    gbuffer_ps_output output;
    output.gbuffer = ne_encode_gbuffer( s );
    output.motion = ne_clip_to_uv( input.current_clip ) - ne_clip_to_uv( input.previous_clip );
    return output;
}

// ---------------------------------------------------------------------------------------------
// 影(深度だけ)
// ---------------------------------------------------------------------------------------------

float4 terrain_shadow_vs( uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID ) : SV_Position
{
    return mul( g_frame.view_projection, float4( terrain_vertex( vertex_id, instance_id ), 1.0f ) );
}
