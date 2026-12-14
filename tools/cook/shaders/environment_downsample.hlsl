// パノラマの mip を 1 つ作る: mip − 1 の 2 × 2 の平均(奇数の大きさは端を繰り返す)。8 × 8 の画素

#include "environment_bake.hlsli"

ConstantBuffer<ne::shader::environment_downsample_constants> g_downsample : register( b0, space0 );
RWByteAddressBuffer g_levels : register( u0, space0 );

[numthreads( bake_group_size, bake_group_size, 1 )]
void environment_downsample_cs( uint3 id : SV_DispatchThreadID )
{
    const panorama_level source = panorama_level_at( g_downsample.panorama, g_downsample.mip - 1 );
    const panorama_level target = panorama_level_at( g_downsample.panorama, g_downsample.mip );
    if( id.x >= target.width || id.y >= target.height )
    {
        return;
    }
    float3 sum = 0.0f;
    [unroll] for( uint i = 0; i < 4; ++i )
    {
        const uint x = min( id.x * 2 + i % 2, source.width - 1 );
        const uint y = min( id.y * 2 + i / 2, source.height - 1 );
        sum += unpack_half3( g_levels.Load2( panorama_texel_address( source, x, y ) ) );
    }
    const uint3 h = f32tof16( sum * 0.25f );
    g_levels.Store2( panorama_texel_address( target, id.x, id.y ), uint2( h.x | ( h.y << 16 ), h.z | ( 0x3c00u << 16 ) ) );   // a = 1
}
