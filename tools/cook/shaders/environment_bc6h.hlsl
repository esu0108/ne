// 環境マップの BC6H の圧縮: u0 の画素(half4)の 4 × 4 を 1 ブロックにする(→ u1)。8 × 8 × 面

#include "ne/bc6h_encode.hlsli"
#include "environment_bake_interop.h"

ConstantBuffer<ne::shader::environment_bc6h_constants> g_bc6h : register( b0, space0 );
RWByteAddressBuffer g_texels : register( u0, space0 );
RWByteAddressBuffer g_blocks : register( u1, space0 );

// 4 より小さい mip は端の画素を繰り返す
float3 load_texel( uint face, uint2 texel )
{
    const uint size = g_bc6h.face_size;
    const uint2 p = min( texel, uint2( size - 1, size - 1 ) );
    const uint2 v = g_texels.Load2( ( g_bc6h.texel_offset + ( face * size + p.y ) * size + p.x ) * 8 );
    return f16tof32( uint3( v.x & 0xffffu, v.x >> 16, v.y & 0xffffu ) );
}

[numthreads( ne::shader::environment_bake_group_size, ne::shader::environment_bake_group_size, 1 )]
void environment_bc6h_cs( uint3 id : SV_DispatchThreadID )
{
    const uint blocks = ( g_bc6h.face_size + 3 ) / 4;
    if( id.x >= blocks || id.y >= blocks )
    {
        return;
    }
    float3 texels[ 16 ];
    [unroll] for( uint i = 0; i < 16; ++i )
    {
        texels[ i ] = load_texel( id.z, id.xy * 4 + uint2( i % 4, i / 4 ) );
    }
    const uint4 block = bc6h_encode_block( texels, g_bc6h.quality != 0 );
    g_blocks.Store4( ( g_bc6h.block_offset + ( id.z * blocks + id.y ) * blocks + id.x ) * 16, block );
}
