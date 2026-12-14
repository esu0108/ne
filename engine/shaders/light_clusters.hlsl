// ne.light_clusters: 視錐台のクラスタ(ne/interop/light_clusters.h)ごとに、重なる点光源・スポットライトの番号を一覧にする。
// 1スレッドが1クラスタ。光の境界球(ビュー空間。C++ が求める)を 64 個ずつグループ共有メモリに読み、
// クラスタのビュー空間の AABB と球の重なりを調べる。

#include "ne/bindless.hlsli"
#include "ne/view.hlsli"
#include "ne/interop/light_clusters.h"

#include "interop/light_clusters.h"

ConstantBuffer<ne::shader::light_cull_constants> g_cull : register( b0, space0 );
RWByteAddressBuffer g_clusters : register( u0, space0 );

groupshared float4 s_spheres[ ne::shader::light_cluster_group_size ];

// クラスタのビュー空間の AABB(カメラは -Z を向く)
void cluster_bounds( uint cluster, ne::shader::light_cluster_header h, out float3 lo, out float3 hi )
{
    const uint tx = cluster % ne::shader::light_cluster_tiles_x;
    const uint ty = ( cluster / ne::shader::light_cluster_tiles_x ) % ne::shader::light_cluster_tiles_y;
    const uint slice = cluster / ( ne::shader::light_cluster_tiles_x * ne::shader::light_cluster_tiles_y );

    // 段の式の逆: 距離 = exp( ( 段 - bias ) / scale )
    const float near_depth = exp( ( float( slice ) - h.slice_bias ) / h.slice_scale );
    const float far_depth = slice + 1 == ne::shader::light_cluster_slices ? g_cull.last_far
                                                                          : exp( ( float( slice + 1 ) - h.slice_bias ) / h.slice_scale );
    const float2 ndc_lo = float2( float( tx ) / ne::shader::light_cluster_tiles_x * 2.0f - 1.0f,
                                  1.0f - float( ty + 1 ) / ne::shader::light_cluster_tiles_y * 2.0f );
    const float2 ndc_hi = float2( float( tx + 1 ) / ne::shader::light_cluster_tiles_x * 2.0f - 1.0f,
                                  1.0f - float( ty ) / ne::shader::light_cluster_tiles_y * 2.0f );
    const float2 scale = float2( 1.0f / ne_view.projection_scale.x, 1.0f / ne_view.projection_scale.y );
    // 角は距離に比例するので、近い側と遠い側の4隅の最小と最大
    const float2 a = ndc_lo * scale * near_depth;
    const float2 b = ndc_hi * scale * near_depth;
    const float2 c = ndc_lo * scale * far_depth;
    const float2 d = ndc_hi * scale * far_depth;
    lo = float3( min( min( a, b ), min( c, d ) ), -far_depth );
    hi = float3( max( max( a, b ), max( c, d ) ), -near_depth );
}

[numthreads( ne::shader::light_cluster_group_size, 1, 1 )]
void light_cull_cs( uint3 id : SV_DispatchThreadID, uint group_index : SV_GroupIndex )
{
    const ne::shader::light_cluster_header h = g_clusters.Load<ne::shader::light_cluster_header>( 0 );
    const uint cluster = id.x;
    const bool active = cluster < ne::shader::light_cluster_count;
    float3 lo = float3( 0.0f, 0.0f, 0.0f );
    float3 hi = float3( 0.0f, 0.0f, 0.0f );
    if( active )
    {
        cluster_bounds( cluster, h, lo, hi );
    }

    const uint first = ne::shader::light_clusters_indices_offset + cluster * ne::shader::max_lights_per_cluster * 4;
    uint count = 0;
    for( uint base = 0; base < h.light_count; base += ne::shader::light_cluster_group_size )
    {
        // グループで 64 個の境界球を読む(全スレッドが同じ回数だけ回る)
        const uint load = base + group_index;
        if( load < h.light_count )
        {
            const ne::shader::local_light light =
                g_clusters.Load<ne::shader::local_light>( ne::shader::light_clusters_lights_offset + load * 64 );
            s_spheres[ group_index ] = float4( light.view_center, light.cull_radius );
        }
        GroupMemoryBarrierWithGroupSync();

        const uint batch = min( ne::shader::light_cluster_group_size, h.light_count - base );
        if( active )
        {
            for( uint i = 0; i < batch; ++i )
            {
                const float4 sphere = s_spheres[ i ];
                const float3 nearest = clamp( sphere.xyz, lo, hi );
                const float3 offset = sphere.xyz - nearest;
                if( dot( offset, offset ) <= sphere.w * sphere.w && count < ne::shader::max_lights_per_cluster )
                {
                    g_clusters.Store( first + count * 4, base + i );
                    ++count;
                }
            }
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if( active )
    {
        g_clusters.Store( ne::shader::light_clusters_counts_offset + cluster * 4, count );
    }
}
