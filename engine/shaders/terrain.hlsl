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
#include "terrain_ground_texel.hlsli"

// RVT(terrain_virtual_texture.hlsli): GBuffer(ne.terrain_equal)はページの要求を u0 に書き、ページを作るコンピュートはアトラスへ書く
RWByteAddressBuffer g_vt_requests : register( u0, space0 );
RWTexture2D<float4> g_vt_color : register( u0, space0 );
RWTexture2D<float4> g_vt_tint : register( u1, space0 );
RWTexture2D<float4> g_vt_normal : register( u2, space0 );
RWTexture2D<float4> g_vt_surface : register( u3, space0 );
RWTexture2D<float4> g_vt_vary : register( u4, space0 );
#define NE_TERRAIN_VT_REQUESTS
#include "terrain_virtual_texture.hlsli"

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

struct gbuffer_ps_output
{
    ne_gbuffer_output gbuffer;     // SV_Target0〜4
    float2 motion : SV_Target5;    // motion_vectors
};

static const float3 terrain_debug_colors[ 8 ] = { float3( 0.9f, 0.9f, 0.9f ), float3( 0.2f, 0.8f, 0.2f ), float3( 0.9f, 0.85f, 0.1f ), float3( 1.0f, 0.5f, 0.1f ),
                                                 float3( 0.9f, 0.15f, 0.1f ), float3( 0.6f, 0.2f, 0.9f ), float3( 0.2f, 0.3f, 1.0f ), float3( 0.2f, 0.9f, 0.9f ) };

// virtual_texture なら、地面の値を見た目をためたページ(RVT)から読む(本体の地形で、置いてあるページがあれば)
gbuffer_ps_output terrain_gbuffer( gbuffer_vs_output input, bool virtual_texture )
{
    if( input.hole > 0.999f )
    {
        discard;   // 内側の層が描く(穴の縁にかかる三角形は残す: 沈めた頂点へ下がるスカート)
    }
    const uint debug = g_frame.debug;
    if( ( debug & ne::shader::terrain_debug_flat ) != 0u )
    {
        // 頂点・ラスタライズと G バッファーを書く時間だけを測る
        ne_surface flat = ne_default_surface();
        flat.normal = float3( 0.0f, 1.0f, 0.0f );
        flat.base_color = float3( 0.4f, 0.4f, 0.4f );
        flat.roughness = 0.9f;
        flat.specular = 0.5f;
        flat.flags |= ne_gbuffer_flag_static;
        gbuffer_ps_output output;
        output.gbuffer = ne_encode_gbuffer( flat );
        output.motion = ne_clip_to_uv( input.current_clip ) - ne_clip_to_uv( input.previous_clip );
        return output;
    }
    const float3 dpdx = ddx( input.world );
    const float3 dpdy = ddy( input.world );
    // 位置で決まる部分(terrain_ground_texel)と、見る向き・距離・時間で変わる部分を分けて求める
    terrain_ground_texel texel;
    uint level = 0xFFu;   // ためたページのレベル(読まなければ 0xFF)
    if( !virtual_texture || g_frame.vt.table == ne::shader::invalid_index ||
        !terrain_vt_texel( input.world, dpdx, dpdy, texel, level ) )
    {
        texel = terrain_ground_texel_at( input.world, dpdx, dpdy, debug );
    }
    ne_surface s = terrain_ground_surface( texel, input.world, dpdx, dpdy );
    s.base_color = terrain_apply_overlay( s.base_color, input.world, terrain_pixel_footprint( dpdx, dpdy ) );
    s.emissive = float3( 0.0f, 0.0f, 0.0f );
    s.flags |= ne_gbuffer_flag_static;
    if( ( debug & ne::shader::terrain_debug_show_lod ) != 0u )
    {
        s.base_color = terrain_debug_colors[ input.level % 8u ];
    }
    if( ( debug & ne::shader::terrain_debug_show_vt ) != 0u )
    {
        // ためたページのレベルの色(読まなかった所は黒)
        s.base_color = level == 0xFFu ? float3( 0.0f, 0.0f, 0.0f ) : terrain_debug_colors[ level % 8u ] * ( level >= 8u ? 0.5f : 1.0f );
    }

    gbuffer_ps_output output;
    output.gbuffer = ne_encode_gbuffer( s );
    output.motion = ne_clip_to_uv( input.current_clip ) - ne_clip_to_uv( input.previous_clip );
    return output;
}

// プリパスなし(ne.terrain。深度も書く): 毎ピクセル求める(要るページを要求すると、隠れたピクセルの分まで要求してしまうので読まない)
gbuffer_ps_output terrain_gbuffer_ps( gbuffer_vs_output input )
{
    return terrain_gbuffer( input, false );
}

// プリパスの後(ne.terrain_equal。深度が等しいピクセルだけ): ためたページを読み、要るページを要求する。
// UAV に書くので、深度の比較を先にすることを明示する(しないとプリパスで隠れたピクセルもシェーダーが動く)
[earlydepthstencil]
gbuffer_ps_output terrain_gbuffer_vt_ps( gbuffer_vs_output input )
{
    return terrain_gbuffer( input, true );
}

// ページを作る(ne.terrain の terrain_vt.bake): 仕事(terrain_vt::job)ごとに、枠の全テクセル(縁を含む)の地面の値を求めてアトラスへ書く。
// グループの z が仕事の番号。テクセルの真ん中の地面の点で、画面の 1 ピクセルの代わりにテクセルの大きさで求める
[numthreads( ne::shader::terrain_vt::group, ne::shader::terrain_vt::group, 1 )]
void terrain_vt_bake_cs( uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID )
{
    const ne::shader::terrain_vt::frame vt = g_frame.vt;
    const ByteAddressBuffer jobs = g_buffers[ vt.jobs ];
    if( group.z >= jobs.Load( 0 ) || id.x >= ne::shader::terrain_vt::slot_texels || id.y >= ne::shader::terrain_vt::slot_texels )
    {
        return;
    }
    const uint4 job = jobs.Load4( 16u + group.z * 16u );   // slot, level, page
    const float size = ne::shader::terrain_vt::page_size( vt.texel, job.y );
    const float t = size / float( ne::shader::terrain_vt::page_texels );
    const float2 corner = ( float2( job.zw ) - float( ne::shader::terrain_vt::page_bias ) ) * size;
    const float2 xz = corner + ( float2( id.xy ) - float( ne::shader::terrain_vt::border ) + 0.5f ) * t;
    // 地面に沿ったテクセルの x・z の向きの変化(テクスチャの mip と、細かすぎる模様を消す所)
    const float sx = ( terrain_height( xz + float2( t, 0.0f ) ) - terrain_height( xz - float2( t, 0.0f ) ) ) * 0.5f;
    const float sz = ( terrain_height( xz + float2( 0.0f, t ) ) - terrain_height( xz - float2( 0.0f, t ) ) ) * 0.5f;
    const float3 world = float3( xz.x, terrain_height( xz ), xz.y );
    const terrain_vt_texels e = terrain_vt_encode( terrain_ground_texel_at( world, float3( t, sx, 0.0f ), float3( 0.0f, sz, t ), g_frame.debug ), vt.far_covers );
    const uint2 target = uint2( job.x % vt.slots_x, job.x / vt.slots_x ) * ne::shader::terrain_vt::slot_texels + id.xy;
    g_vt_color[ target ] = e.color;
    g_vt_tint[ target ] = e.tint;
    g_vt_normal[ target ] = e.normal;
    g_vt_surface[ target ] = e.surface;
    g_vt_vary[ target ] = e.vary;
}

// デプスプリパス(ne.terrain の gpu.depth): GBuffer と同じ頂点シェーダーで深度だけを書く。穴の中は GBuffer と同じく捨てる
void terrain_depth_ps( gbuffer_vs_output input )
{
    if( input.hole > 0.999f )
    {
        discard;
    }
}

// ---------------------------------------------------------------------------------------------
// 影(深度だけ)
// ---------------------------------------------------------------------------------------------

float4 terrain_shadow_vs( uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID ) : SV_Position
{
    return mul( g_frame.view_projection, float4( terrain_vertex( vertex_id, instance_id ), 1.0f ) );
}
