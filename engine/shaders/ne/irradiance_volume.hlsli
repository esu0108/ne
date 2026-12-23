// 照度のボリューム(スロット irradiance_volumes)を読む。並びは ne/interop/irradiance_volume.h。ne.lighting が使う。
// 位置を含むボリュームのうち先のものから、葉のブリックの 8 つのプローブを三線形で混ぜた SH L1 と重みを返す
// (ボリュームの端の fade の内側で重みを 0 から 1 にする。どのボリュームにも無ければ重み 0)。SH は 1 回だけ読み、表と裏の照度は
// sh_l1::irradiance() に向きを変えて渡す
#ifndef NE_IRRADIANCE_VOLUME_HLSLI
#define NE_IRRADIANCE_VOLUME_HLSLI

#include "ne/bindless.hlsli"
#include "ne/interop/irradiance_volume.h"

// ボリューム volume のローカルの位置 local を含む葉のブリック(無ければ irradiance_entry_empty)。
// position はブリックの中のプローブの単位の位置(0〜4)
uint ne_irradiance_find_brick( ne::shader::irradiance_volume_gpu volume, float3 local, out float3 position )
{
    position = float3( 0.0f, 0.0f, 0.0f );
    const float3 from_corner = local + 0.5f * volume.size;
    float extent = volume.coarse_spacing * float( ne::shader::irradiance_brick_cells );
    const uint3 cell = min( uint3( max( from_corner, 0.0f ) / extent ), volume.top_counts - 1u );
    uint entry = g_buffers[ volume.tree ].Load( ( cell.x + volume.top_counts.x * ( cell.y + volume.top_counts.y * cell.z ) ) * 4 );
    uint3 coord = cell;
    [loop] for( uint level = 1; level < volume.levels && entry != ne::shader::irradiance_entry_empty && ( entry & ne::shader::irradiance_entry_node ) != 0;
                ++level )
    {
        extent *= 0.5f;
        const uint3 child = clamp( uint3( max( from_corner, 0.0f ) / extent ), coord * 2u, coord * 2u + 1u );
        const uint node = entry & ~ne::shader::irradiance_entry_node;
        entry = g_buffers[ volume.tree ].Load( ( volume.node_offset + node * 8u + ne::shader::irradiance_child_index( child - coord * 2u ) ) * 4 );
        coord = child;
    }
    if( entry == ne::shader::irradiance_entry_empty || ( entry & ne::shader::irradiance_entry_node ) != 0 )
    {
        return ne::shader::irradiance_entry_empty;
    }
    const uint4 brick = g_buffers[ volume.bricks ].Load4( entry * 16 );
    const float spacing = volume.coarse_spacing / float( 1u << brick.w );
    const float3 origin = -0.5f * volume.size + float3( brick.xyz ) * ( spacing * float( ne::shader::irradiance_brick_cells ) );
    position = clamp( ( local - origin ) / spacing, 0.0f, float( ne::shader::irradiance_brick_cells ) );
    return entry;
}

// 葉のブリック brick の中の位置 position(0〜4)の SH L1(アトラスの x・y は双線形、z は隣の 2 つの面を混ぜる)
ne::shader::sh_l1::rgb ne_irradiance_atlas_sh( ne::shader::irradiance_volume_gpu volume, uint brick, float3 position )
{
    const float z0 = min( floor( position.z ), float( ne::shader::irradiance_brick_cells - 1 ) );
    const float fz = position.z - z0;
    const float2 origin = float2( ne::shader::irradiance_atlas_origin( brick, volume.atlas_row_bricks ) );
    const float face = float( ne::shader::irradiance_brick_probes );
    const float2 uv0 = ( origin + float2( z0 * face + position.x, position.y ) + 0.5f ) * volume.atlas_inverse_size;
    const float2 uv1 = uv0 + float2( face * volume.atlas_inverse_size.x, 0.0f );
    const float4 t0 = lerp( g_textures[ volume.atlas0 ].SampleLevel( g_linear_clamp, uv0, 0.0f ), g_textures[ volume.atlas0 ].SampleLevel( g_linear_clamp, uv1, 0.0f ), fz );
    const float4 t1 = lerp( g_textures[ volume.atlas1 ].SampleLevel( g_linear_clamp, uv0, 0.0f ), g_textures[ volume.atlas1 ].SampleLevel( g_linear_clamp, uv1, 0.0f ), fz );
    const float4 t2 = lerp( g_textures[ volume.atlas2 ].SampleLevel( g_linear_clamp, uv0, 0.0f ), g_textures[ volume.atlas2 ].SampleLevel( g_linear_clamp, uv1, 0.0f ), fz );
    return ne::shader::irradiance_sh_of( t0, t1, t2 );
}

// 読む位置をカメラへの向きにずらす長さ(法線の向きのずらし bias に掛ける)
static const float ne_irradiance_view_bias = 0.5f;

struct ne_irradiance_volume_sample
{
    ne::shader::sh_l1::rgb sh;   // SH L1(sh_l1::irradiance() で照度 ÷ π にする)
    float weight;                // 0 なら値は無い
};

// ワールドの位置 position・単位の法線 normal・カメラへの単位の向き v の SH と重み。volumes はスロット irradiance_volumes
// (invalid_index なら重み 0)。読む位置は normal と v の向きに少しずらす(面の裏のプローブを避ける)
ne_irradiance_volume_sample ne_sample_irradiance_volume( uint volumes, float3 position, float3 normal, float3 v )
{
    ne_irradiance_volume_sample found;
    found.sh = ne::shader::sh_l1::zero();
    found.weight = 0.0f;
    if( volumes == ne::shader::invalid_index )
    {
        return found;
    }
    const uint count = min( g_buffers[ volumes ].Load( 0 ), ne::shader::max_irradiance_volumes );
    [loop] for( uint i = 0; i < count; ++i )
    {
        const ne::shader::irradiance_volume_gpu volume = g_buffers[ volumes ].Load<ne::shader::irradiance_volume_gpu>(
            sizeof( ne::shader::irradiance_volume_header ) + i * sizeof( ne::shader::irradiance_volume_gpu ) );
        const float3 at = position + normal * volume.bias + v * ( volume.bias * ne_irradiance_view_bias );
        const float3 local = mul( volume.to_local, float4( at, 1.0f ) );
        const float3 inside = 0.5f * volume.size - abs( local );
        if( any( inside < 0.0f ) )
        {
            continue;
        }
        float3 brick_position;
        const uint brick = ne_irradiance_find_brick( volume, local, brick_position );
        if( brick == ne::shader::irradiance_entry_empty )
        {
            continue;
        }
        found.sh = ne_irradiance_atlas_sh( volume, brick, brick_position );
        found.weight = saturate( min( inside.x, min( inside.y, inside.z ) ) / max( volume.fade, 1e-4f ) );
        return found;
    }
    return found;
}

#endif
