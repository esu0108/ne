// 環境マップのベイクの共通の処理: パノラマの読み方。向き(キューブマップの面・パノラマ)と GGX の見本は
// ne/interop/sampling.h(エンジンの CPU のベイク render::bake_environment() と同じ)、定数は environment_bake_interop.h
#ifndef NE_COOK_ENVIRONMENT_BAKE_HLSLI
#define NE_COOK_ENVIRONMENT_BAKE_HLSLI

#include "ne/bindless.hlsli"
#include "ne/brdf.hlsli"
#include "ne/interop/sampling.h"

#include "environment_bake_interop.h"

static const uint bake_group_size = ne::shader::environment_bake_group_size;

// --- パノラマ ---

// パノラマの 1 つの mip の場所と大きさ
struct panorama_level
{
    uint offset;   // 先頭の画素
    uint width;
    uint height;
};

panorama_level panorama_level_at( ne::shader::environment_panorama panorama, uint mip )
{
    panorama_level level = { 0u, panorama.width, panorama.height };
    for( uint m = 0; m < mip; ++m )
    {
        level.offset += level.width * level.height;
        level.width = max( level.width / 2, 1u );
        level.height = max( level.height / 2, 1u );
    }
    return level;
}

uint panorama_texel_address( panorama_level level, uint x, uint y )
{
    return ( level.offset + y * level.width + x ) * 8;
}

float3 unpack_half3( uint2 v )
{
    return f16tof32( uint3( v.x & 0xffffu, v.x >> 16, v.y & 0xffffu ) );
}

// 1 つの mip の双線形(u は繰り返し、v は端の画素で止める)
float3 sample_panorama_level( ne::shader::environment_panorama panorama, float2 uv, uint mip )
{
    const panorama_level level = panorama_level_at( panorama, mip );
    const float2 p = uv * float2( level.width, level.height ) - 0.5f;
    const float2 base = floor( p );
    const float2 f = p - base;
    const int w = int( level.width );
    const int x0 = ( ( int( base.x ) % w ) + w ) % w;
    const int x1 = ( x0 + 1 ) % w;
    const int y0 = clamp( int( base.y ), 0, int( level.height ) - 1 );
    const int y1 = clamp( int( base.y ) + 1, 0, int( level.height ) - 1 );
    const ByteAddressBuffer texels = g_buffers[ panorama.buffer ];
    const float3 c00 = unpack_half3( texels.Load2( panorama_texel_address( level, uint( x0 ), uint( y0 ) ) ) );
    const float3 c10 = unpack_half3( texels.Load2( panorama_texel_address( level, uint( x1 ), uint( y0 ) ) ) );
    const float3 c01 = unpack_half3( texels.Load2( panorama_texel_address( level, uint( x0 ), uint( y1 ) ) ) );
    const float3 c11 = unpack_half3( texels.Load2( panorama_texel_address( level, uint( x1 ), uint( y1 ) ) ) );
    return lerp( lerp( c00, c10, f.x ), lerp( c01, c11, f.x ), f.y );
}

// mip の間も補間する(lod は 0〜mips − 1 に収める)
float3 sample_panorama( ne::shader::environment_panorama panorama, float2 uv, float lod )
{
    const float clamped = clamp( lod, 0.0f, float( panorama.mips - 1 ) );
    const uint mip = uint( clamped );
    const uint next = min( mip + 1, panorama.mips - 1 );
    const float3 a = sample_panorama_level( panorama, uv, mip );
    return mip == next ? a : lerp( a, sample_panorama_level( panorama, uv, next ), clamped - float( mip ) );
}

// 向き d の、立体角 solid_angle の広さで平均した放射輝度(パノラマの mip で近似する)。
// 広さの一辺(ラジアン)を縦の画素(π ÷ 高さ)で測って mip を選ぶ。横の画素は極に近いほど狭いが、そこは同じ所を
// 何度もコピーしているだけなので、縦で決める(横で決めると極がぼけすぎる)
float3 panorama_radiance( ne::shader::environment_panorama panorama, float3 d, float solid_angle, float lod_bias )
{
    return sample_panorama( panorama, ne::shader::sampling::panorama_uv( d ), log2( sqrt( solid_angle ) * float( panorama.height ) / ne_pi ) + lod_bias );
}

#endif
