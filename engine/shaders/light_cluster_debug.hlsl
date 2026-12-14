// ne.debug.light_clusters: ピクセルのクラスタの光の数を色で重ねる(青 → 緑 → 黄 → 赤。光の無いクラスタはそのまま)

#include "ne/bindless.hlsli"
#include "ne/light_clusters.hlsli"

#include "interop/light_clusters.h"

ConstantBuffer<ne::shader::light_cluster_debug_constants> g_debug : register( b0, space0 );
RWTexture2D<float4> g_debug_out : register( u0, space0 );

float3 heat( float t )
{
    const float3 cold = float3( 0.0f, 0.1f, 1.0f );
    const float3 mid = float3( 0.0f, 1.0f, 0.2f );
    const float3 warm = float3( 1.0f, 0.9f, 0.0f );
    const float3 hot = float3( 1.0f, 0.0f, 0.0f );
    t = saturate( t ) * 3.0f;
    return t < 1.0f ? lerp( cold, mid, t ) : ( t < 2.0f ? lerp( mid, warm, t - 1.0f ) : lerp( warm, hot, t - 2.0f ) );
}

[numthreads( ne::shader::light_cluster_debug_group_size, ne::shader::light_cluster_debug_group_size, 1 )]
void debug_light_clusters_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_debug.width || id.y >= g_debug.height )
    {
        return;
    }
    const int2 pixel = int2( id.xy );
    const float4 color = g_textures[ g_debug.color_in ].Load( int3( pixel, 0 ) );
    const float depth = g_textures[ g_debug.depth ].Load( int3( pixel, 0 ) ).r;
    if( depth <= 0.0f )
    {
        g_debug_out[ pixel ] = color;
        return;
    }
    ByteAddressBuffer clusters = g_buffers[ g_debug.clusters ];
    const ne::shader::light_cluster_header h = clusters.Load<ne::shader::light_cluster_header>( 0 );
    const uint cluster = ne_light_cluster_of( h, id.xy, g_debug.width, g_debug.height, depth );
    const uint count = clusters.Load( ne::shader::light_clusters_counts_offset + cluster * 4 );
    const float3 overlay = count == 0 ? float3( 0.0f, 0.0f, 0.0f ) : heat( float( count ) / g_debug.full_count );
    g_debug_out[ pixel ] = float4( lerp( color.rgb, overlay, count == 0 ? 0.0f : 0.6f ), color.a );
}
