// ne.light_probes のレイのベイク(DXR 1.1、cs_6_5): プローブ(格子の点 + 再配置のずれ)から、射影と同じ区画
// (light_probe_blocks.hlsli。キューブの 6 面 × light_probe_reduced_size²)ごとに rays_per_block 本のレイをシーンの TLAS に飛ばし、
// 区画にまとめて書く。射影(light_probe_project.hlsl の light_probe_project_rays_cs)がマップ・状態・再配置にする。
// 1 グループが 1 つのプローブ(SV_GroupID.x がこのフレームの更新の番号)。
//
// - 区画の中の向きは R2 列(Roberts 2018)でずらす(frame ごとに列の先を変える。dynamic の撮り直しで区画の中を埋めていく)。
// - 表から当たった面: 色は light_probe_shading.hlsli(太陽の見え方は影のレイ)。テクスチャの mip は区画の広がりの ray cone。
// - 裏から当たった面(DXR の三角形の裏。ne の表は反時計回りで、DXR の既定の表と同じ): 裏面。
// - 当たらない: 空(環境マップか半球の色)、距離は上限。

#include "ne/interop/sampling.h"
#include "ne/raytracing.hlsli"

#include "bake_ray_shading.hlsli"
#include "light_probe_blocks.hlsli"
#include "light_probe_shading.hlsli"

ConstantBuffer<ne::shader::light_probe_trace_constants> g_trace : register( b0, space0 );
ConstantBuffer<ne::shader::light_probe_trace_frame> g_frame : register( b1, space0 );

RWByteAddressBuffer g_traced : register( u0, space0 );

static const uint group_size = ne::shader::light_probe_project_group_size;

groupshared ne::shader::light_probe_hits gs_hits[ group_size ];
groupshared float gs_covered[ group_size ];

// 向き direction の 1 本のレイ。当たった所の放射輝度と距離(向きの長さ 1)、裏面か
float3 trace_sample( float3 origin, float3 direction, float max_distance, float cone_spread, out float distance, out bool back )
{
    const ne::shader::bake_lighting lighting = g_frame.lighting;
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = direction;
    ray.TMin = 0.0f;
    ray.TMax = far_away;
    const ne_ray_hit hit = ne_trace_closest( g_trace.scene, ray, ne::shader::raytracing_mask_static );
    back = false;
    distance = max_distance;
    if( !hit.hit )
    {
        return ne_sky_radiance( lighting.environment, direction );
    }
    distance = hit.distance;
    if( !hit.front_face )
    {
        back = true;
        return float3( 0.0f, 0.0f, 0.0f );
    }
    const ne_hit_point surface_hit = ne_hit_surface( g_trace.scene, hit, ray, 0.0f, cone_spread );
    const float3 v = -direction;
    return bake_traced_sun_light( g_trace.scene, lighting, surface_hit, v, ne::shader::raytracing_mask_static ) + light_probe_indirect( lighting, surface_hit.surface, surface_hit.position, v );
}

[numthreads( group_size, 1, 1 )]
void light_probe_trace_cs( uint3 group : SV_GroupID, uint thread : SV_GroupIndex )
{
    const uint update = group.x;
    const uint probe = probe_entry( g_frame.probes, update );
    const float4 cell = g_frame.positions[ update ];   // xyz 格子の点、w 距離の上限
    const float3 origin = cell.xyz + ne_load_probe_state( g_buffers[ g_frame.lighting.light_probes ], probe ).xyz;
    const float max_distance = cell.w;
    const uint rays = clamp( g_trace.rays_per_block, 1u, ne::shader::light_probe_max_rays_per_block );
    const float cone_spread = 2.0f / ( float( reduced ) * sqrt( float( rays ) ) );   // 1 本が受け持つ面の幅(前の向きの距離 1 で)
    const uint base = update * ne::shader::light_probe_traced_stride;

    ne::shader::light_probe_hits hits = empty_hits();
    float covered = 0.0f;
    [loop] for( uint b = thread; b < block_count; b += group_size )
    {
        const uint face = b / ( reduced * reduced );
        const uint r = b % ( reduced * reduced );
        block_sum block = empty_block();
        [loop] for( uint i = 0; i < rays; ++i )
        {
            const float2 xy = float2( r % reduced, r / reduced ) + ne::shader::sampling::r2( g_trace.frame * rays + i );
            const float3 d = cube_direction_at( face, xy, float( reduced ) );
            const float3 direction = normalize( d );
            float distance;
            bool back;
            const float3 radiance = trace_sample( origin, direction, max_distance, cone_spread, distance, back );
            add_sample( block, hits, direction, cube_solid_angle( d, float( reduced ) ) / float( rays ), radiance, distance, back, max_distance );
        }
        covered += block.total;
        g_traced.Store2( base + ne::shader::light_probe_traced_radiance_offset + b * 8, block_radiance( block ) );
        g_traced.Store( base + ne::shader::light_probe_traced_distance_offset + b * 4, block_distance( block ) );
    }

    gs_hits[ thread ] = hits;
    gs_covered[ thread ] = covered;
    GroupMemoryBarrierWithGroupSync();
    if( thread != 0 )
    {
        return;
    }
    ne::shader::light_probe_hits total = empty_hits();
    float total_covered = 0.0f;
    for( uint i = 0; i < group_size; ++i )
    {
        merge_hits( total, gs_hits[ i ] );
        total_covered += gs_covered[ i ];
    }
    ne::shader::light_probe_traced_summary summary;
    summary.hits = total;
    summary.covered = total_covered;
    summary.padding = float2( 0.0f, 0.0f );
    g_traced.Store<ne::shader::light_probe_traced_summary>( base, summary );
}
