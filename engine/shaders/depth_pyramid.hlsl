// 深度のピラミッド(ne/interop/screen_trace.h の level 1〜):セルごとに、受け持つ所の一番手前の深度(reversed-Z なので最大)。
// farthest のときは一番奥(最小。物体が隠れているかを調べる)。
// 1 回のディスパッチで 4 段まで: 1 スレッドが読む段の 2x2 から 1 セルを作り、グループの中で 8x8 → 4x4 → 2x2 → 1x1 とまとめる。
// 読む段の端の外は端の値を繰り返す(大きさは ceil で半分にしていく)
#include "ne/bindless.hlsli"

#include "interop/depth_pyramid.h"

ConstantBuffer<ne::shader::depth_pyramid_constants> g_pyramid : register( b0, space0 );

RWTexture2D<float> g_out0 : register( u0, space0 );
RWTexture2D<float> g_out1 : register( u1, space0 );
RWTexture2D<float> g_out2 : register( u2, space0 );
RWTexture2D<float> g_out3 : register( u3, space0 );
RWTexture2D<float> g_source : register( u4, space0 );   // 2 回目から: 前のディスパッチが書いた一番粗い段

groupshared float g_cells[ ne::shader::depth_pyramid_group_size ][ ne::shader::depth_pyramid_group_size ];

float load_source( int2 cell )
{
    const int2 clamped = min( cell, int2( g_pyramid.source_width, g_pyramid.source_height ) - 1 );
    if( g_pyramid.source != ne::shader::invalid_index )
    {
        return g_textures[ g_pyramid.source ].Load( int3( clamped, 0 ) ).r;
    }
    return g_source[ clamped ];
}

// 2 つの深度のうち残すほう
float keep( float a, float b ) { return g_pyramid.farthest != 0u ? min( a, b ) : max( a, b ); }

// 読む段から level + 1 段下の段のセル cell に書く(大きさの外は書かない)
void store_level( uint level, uint2 cell, float value )
{
    const uint shift = level + 1u;
    const uint2 size = ( uint2( g_pyramid.source_width, g_pyramid.source_height ) + ( 1u << shift ) - 1u ) >> shift;
    if( level >= g_pyramid.levels || any( cell >= size ) )
    {
        return;
    }
    switch( level )
    {
    case 0: g_out0[ cell ] = value; break;
    case 1: g_out1[ cell ] = value; break;
    case 2: g_out2[ cell ] = value; break;
    default: g_out3[ cell ] = value; break;
    }
}

[numthreads( ne::shader::depth_pyramid_group_size, ne::shader::depth_pyramid_group_size, 1 )]
void depth_pyramid_cs( uint3 group : SV_GroupID, uint3 local : SV_GroupThreadID )
{
    const uint2 cell = group.xy * ne::shader::depth_pyramid_group_size + local.xy;
    const int2 corner = int2( cell * 2u );
    float value = keep( keep( load_source( corner ), load_source( corner + int2( 1, 0 ) ) ),
                          keep( load_source( corner + int2( 0, 1 ) ), load_source( corner + int2( 1, 1 ) ) ) );
    store_level( 0u, cell, value );
    g_cells[ local.y ][ local.x ] = value;

    [unroll]
    for( uint level = 1u; level < ne::shader::depth_pyramid_levels_per_pass; ++level )
    {
        GroupMemoryBarrierWithGroupSync();
        const uint stride = 1u << level;
        const uint offset = stride >> 1u;
        const bool owner = all( ( local.xy & ( stride - 1u ) ) == 0u );
        if( owner )
        {
            value = keep( keep( g_cells[ local.y ][ local.x ], g_cells[ local.y ][ local.x + offset ] ),
                            keep( g_cells[ local.y + offset ][ local.x ], g_cells[ local.y + offset ][ local.x + offset ] ) );
        }
        GroupMemoryBarrierWithGroupSync();
        if( owner )
        {
            g_cells[ local.y ][ local.x ] = value;
            store_level( level, cell >> level, value );
        }
    }
}
