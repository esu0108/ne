// ne.outline の 2 段目: ジャンプフラッド(Rong & Tan 2006)で、各ピクセルから一番近い「選んだ物のピクセル」までのずれを求める。
// パスの数は log2( 線の太さ ) で決まる(太くしても重くならない)。
//
// 1. outline_seed_cs : 選んだ物が少しでも覆うピクセル(MSAA の見本の 1 つ以上)はずれ 0、無い所は「無し」
// 2. outline_flood_cs: 自分と周りの 8 方向(step ずつ離れた所)が知っている縁のうち、一番近いものを選ぶ。step を半分ずつにして 1 まで
//
// ずれは「自分から縁のピクセルまで」(ピクセル)を R16G16_FLOAT で持つ(太さの上限が小さいので整数のまま正確)

#include "ne/bindless.hlsli"

#include "interop/outline.h"
#include "outline_coverage.hlsli"

ConstantBuffer<ne::shader::outline_flood_constants> g_flood : register( b0, space0 );

RWTexture2D<float2> g_out : register( u0, space0 );

bool has_seed( float2 offset )
{
    return abs( offset.x ) < ne::shader::outline_no_seed;
}

[numthreads( ne::shader::outline_group_size, ne::shader::outline_group_size, 1 )]
void outline_seed_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_flood.width || id.y >= g_flood.height )
    {
        return;
    }
    const bool inside = outline_coverage_at( g_textures[ g_flood.mask ], int2( id.xy ) ).covered > 0.0f;
    g_out[ id.xy ] = inside ? float2( 0.0f, 0.0f ) : ne::shader::outline_no_seed.xx;
}

[numthreads( ne::shader::outline_group_size, ne::shader::outline_group_size, 1 )]
void outline_flood_cs( uint3 id : SV_DispatchThreadID )
{
    const int2 size = int2( g_flood.width, g_flood.height );
    const int2 p = int2( id.xy );
    if( any( p >= size ) )
    {
        return;
    }
    Texture2D seeds = g_textures[ g_flood.seeds ];
    const int step = int( g_flood.step );
    float2 best = ne::shader::outline_no_seed.xx;
    float best_length = 1e30f;
    [unroll] for( int y = -1; y <= 1; ++y )
    {
        [unroll] for( int x = -1; x <= 1; ++x )
        {
            const int2 q = p + int2( x, y ) * step;
            if( any( q < 0 ) || any( q >= size ) )
            {
                continue;
            }
            const float2 offset = seeds.Load( int3( q, 0 ) ).rg;
            if( !has_seed( offset ) )
            {
                continue;
            }
            const float2 candidate = float2( q - p ) + offset;   // 自分から、q が知っている縁まで
            const float length_sq = dot( candidate, candidate );
            if( length_sq < best_length )
            {
                best = candidate;
                best_length = length_sq;
            }
        }
    }
    g_out[ p ] = best;
}
