// スロット light_clusters(点光源・スポットライトとクラスタの一覧)を読み、ピクセルの光を求める。
// バッファの並びは ne/interop/light_clusters.h(C++ と共有する)。
#ifndef NE_LIGHT_CLUSTERS_HLSLI
#define NE_LIGHT_CLUSTERS_HLSLI

#include "ne/bindless.hlsli"
#include "ne/brdf.hlsli"
#include "ne/interop/light_clusters.h"

ne::shader::local_light ne_load_local_light( ByteAddressBuffer clusters, uint index )
{
    return clusters.Load<ne::shader::local_light>( ne::shader::light_clusters_lights_offset + index * 64 );
}

// 距離の二乗 d2 での減衰: 逆二乗に、range で 0 になる窓を掛ける(Frostbite / UE: ( 1 - ( d / r )^4 )^2 / d^2)
float ne_local_light_attenuation( float d2, float range )
{
    const float ratio = d2 / ( range * range );
    const float window = saturate( 1.0f - ratio * ratio );
    return window * window / max( d2, 1e-4f );
}

// 1 つの光の寄与(position はワールド、v は視点への向き)
float3 ne_evaluate_local_light( ne_surface s, float3 position, float3 v, ne::shader::local_light light )
{
    const float3 to_light = light.position - position;
    const float d2 = dot( to_light, to_light );
    if( d2 >= light.range * light.range )
    {
        return float3( 0.0f, 0.0f, 0.0f );
    }
    const float3 l = to_light * rsqrt( max( d2, 1e-8f ) );
    float spot = saturate( dot( -l, light.direction ) * light.spot_scale + light.spot_offset );
    spot *= spot;
    const float3 illuminance = light.intensity * ( ne_local_light_attenuation( d2, light.range ) * spot );
    return ne_evaluate_light( s, v, l, illuminance ) + ne_evaluate_transmission( s, v, l, illuminance );   // 表面下の透過は影なし
}

// クラスタの番号(depth は reversed-Z の深度。0 より大きいこと)
uint ne_light_cluster_of( ne::shader::light_cluster_header h, uint2 pixel, uint width, uint height, float depth )
{
    const float view_depth = h.near_plane / depth;
    const uint slice = ne::shader::light_cluster_slice( view_depth, h.slice_scale, h.slice_bias );
    return ne::shader::light_cluster_index( pixel.x, pixel.y, width, height, slice );
}

// ピクセルのクラスタの光の一覧。光ごとの処理(影など)は使う側が足す:
//     const ne_light_list list = ne_find_light_list( clusters_index, pixel, width, height, depth );
//     for( uint i = 0; i < list.count; ++i )
//     {
//         const uint index = ne_light_list_index( list, i );           // GPU の光の番号(render::local_lights::gpu_lights())
//         const ne::shader::local_light light = ne_light_list_light( list, index );
//         color += ne_evaluate_local_light( s, position, v, light ) * ...;
//     }
struct ne_light_list
{
    uint clusters;   // バインドレス番号(count が 0 なら使わない)
    uint first;      // 光の番号の並びの先頭(バイト)
    uint count;
};

// clusters_index が invalid_index か、光が無ければ空の一覧(depth は reversed-Z の深度。0 より大きいこと)
ne_light_list ne_find_light_list( uint clusters_index, uint2 pixel, uint width, uint height, float depth )
{
    ne_light_list list;
    list.clusters = clusters_index;
    list.first = 0;
    list.count = 0;
    if( clusters_index == ne::shader::invalid_index )
    {
        return list;
    }
    ByteAddressBuffer clusters = g_buffers[ clusters_index ];
    const ne::shader::light_cluster_header h = clusters.Load<ne::shader::light_cluster_header>( 0 );
    if( h.light_count == 0 )
    {
        return list;
    }
    const uint cluster = ne_light_cluster_of( h, pixel, width, height, depth );
    list.count = clusters.Load( ne::shader::light_clusters_counts_offset + cluster * 4 );
    list.first = ne::shader::light_clusters_indices_offset + cluster * ne::shader::max_lights_per_cluster * 4;
    return list;
}

uint ne_light_list_index( ne_light_list list, uint i )
{
    return g_buffers[ list.clusters ].Load( list.first + i * 4 );
}

ne::shader::local_light ne_light_list_light( ne_light_list list, uint index )
{
    return ne_load_local_light( g_buffers[ list.clusters ], index );
}

#endif
