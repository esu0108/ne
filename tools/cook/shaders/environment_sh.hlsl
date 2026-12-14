// 環境マップの SH: パノラマの格子の点の放射輝度を SH(9 係数)に射影し、グループごとの和を u0 に書く(CPU が足して照度にする)

#include "environment_bake.hlsli"
#include "ne/interop/sh.h"

ConstantBuffer<ne::shader::environment_sh_constants> g_sh : register( b0, space0 );
RWByteAddressBuffer g_partials : register( u0, space0 );

static const uint group_threads = ne::shader::environment_sh_group_threads;

groupshared float3 gs_sh[ group_threads ][ ne::shader::sh9_count ];

[numthreads( bake_group_size, bake_group_size, 1 )]
void environment_sh_cs( uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint thread : SV_GroupIndex )
{
    // 格子の点の放射輝度 × 立体角 × 基底
    float3 radiance = 0.0f;
    float3 d = float3( 0.0f, 1.0f, 0.0f );
    if( id.x < g_sh.grid_width && id.y < g_sh.grid_height )
    {
        const float2 uv = ( float2( id.xy ) + 0.5f ) / float2( g_sh.grid_width, g_sh.grid_height );
        const float solid_angle = ( 2.0f * ne_pi / float( g_sh.grid_width ) ) * ( ne_pi / float( g_sh.grid_height ) ) * sin( uv.y * ne_pi );
        d = ne::shader::sampling::panorama_direction( uv );
        radiance = sample_panorama( g_sh.panorama, uv, float( g_sh.grid_mip ) ) * solid_angle;
    }
    const ne::shader::sh9_basis basis = ne::shader::sh9_basis_at( d );
    [unroll] for( uint k = 0; k < ne::shader::sh9_count; ++k )
    {
        gs_sh[ thread ][ k ] = radiance * basis.value[ k ];
    }
    GroupMemoryBarrierWithGroupSync();

    // グループの中で足す
    for( uint stride = group_threads / 2; stride > 0; stride /= 2 )
    {
        if( thread < stride )
        {
            [unroll] for( uint k = 0; k < ne::shader::sh9_count; ++k )
            {
                gs_sh[ thread ][ k ] += gs_sh[ thread + stride ][ k ];
            }
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if( thread == 0 )
    {
        const uint groups_x = ( g_sh.grid_width + bake_group_size - 1 ) / bake_group_size;
        const uint base = ( group.y * groups_x + group.x ) * ne::shader::environment_sh_floats * 4;
        [unroll] for( uint k = 0; k < ne::shader::sh9_count; ++k )
        {
            g_partials.Store3( base + k * 12, asuint( gs_sh[ 0 ][ k ] ) );
        }
        g_partials.Store( base + 27 * 4, 0u );
    }
}
