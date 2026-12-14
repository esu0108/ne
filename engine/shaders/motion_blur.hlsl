// ne.motion_blur: タイルを使ったモーションブラー(McGuire ほか 2012 "A Reconstruction Filter for Plausible Motion Blur"、
// Jimenez 2014 "Next Generation Post Processing in Call of Duty: Advanced Warfare" の高速化)。
//
// 1. motion_blur_tiles_cs: ピクセルごとの動き(ピクセル、半径の上限で切る)と深度をまとめて書き、
//    32x32 ピクセルのタイルごとに最大の動きと最小の長さを求める(1 回の dispatch)
// 2. motion_blur_neighbors_cs: タイルの近傍 3x3 の最大の動きと最小の長さ(ぼかしが隣のタイルから届く分)
// 3. motion_blur_gather_cs: 近傍の最大の動きの向きに沿って読む
//    - 0.5 ピクセルより小さければ、そのままコピーする(止まっている所。タイル単位でそろうので分岐が乱れない)
//    - 近傍の動きの長さがそろっていれば(カメラの動きなど)、深度を見ずに平均する
//    - それ以外は、前後関係と動きの長さで重みを付けて混ぜる(手前の物の縁が後ろへにじまない)

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"
#include "ne/view.hlsli"

#include "interop/motion_blur.h"

ConstantBuffer<ne::shader::motion_blur_constants> g_blur : register( b0, space0 );

RWTexture2D<float4> g_out : register( u0, space0 );
RWTexture2D<float4> g_out_tiles : register( u1, space0 );   // タイルのパスだけ

static const float max_linear_depth = 60000.0f;   // R16F に収める(背景は遠方無限)

// ---- 1. ピクセルごとの動きとタイル ----

// ピクセル p の動き(ピクセル、このフレームの位置 − 前のフレームの位置。半径の上限で切る)と、1 / 深度
float3 pixel_velocity( int2 p, float2 size )
{
    const float depth = g_textures[ g_blur.depth ].Load( int3( p, 0 ) ).r;
    float2 motion;
    if( g_blur.motion != ne::shader::invalid_index && depth > 0.0f )
    {
        motion = g_textures[ g_blur.motion ].Load( int3( p, 0 ) ).rg;
    }
    else
    {
        // 背景とモーションベクトルの無いとき: カメラの動きだけ(深度 0 は無限遠で、回転の分だけ動く)
        const float2 uv = ( float2( p ) + 0.5f ) / size;
        const float4 previous = mul( ne_view.unjittered_reproject, float4( ne_uv_to_ndc( uv ), depth, 1.0f ) );
        motion = previous.w > 1e-6f ? uv - ne_clip_to_uv( previous ) : 0.0f;
    }
    float2 velocity = motion * size * g_blur.scale;
    const float length_sq = dot( velocity, velocity );
    if( length_sq > g_blur.max_radius * g_blur.max_radius )
    {
        velocity *= g_blur.max_radius * rsqrt( length_sq );
    }
    if( any( isnan( velocity ) ) )
    {
        velocity = 0.0f;
    }
    return float3( velocity, min( 1.0f / max( depth, 1e-7f ), max_linear_depth ) );
}

// xy = 一番長い動き、z = その長さの 2 乗、w = 一番短い長さ
groupshared float4 gs_tiles[ ne::shader::motion_blur_tile_threads * ne::shader::motion_blur_tile_threads ];

float4 merge_tiles( float4 a, float4 b )
{
    return float4( b.z > a.z ? b.xyz : a.xyz, min( a.w, b.w ) );
}

[numthreads( ne::shader::motion_blur_tile_threads, ne::shader::motion_blur_tile_threads, 1 )]
void motion_blur_tiles_cs( uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID, uint index : SV_GroupIndex )
{
    const float2 size = float2( g_blur.width, g_blur.height );
    float4 tile = float4( 0.0f, 0.0f, 0.0f, 1e30f );
    [unroll]
    for( int y = 0; y < 2; ++y )
    {
        [unroll]
        for( int x = 0; x < 2; ++x )
        {
            const int2 p = int2( group.xy * ne::shader::motion_blur_tile_size + thread.xy * 2 ) + int2( x, y );
            if( any( p >= int2( size ) ) )
            {
                continue;
            }
            const float3 v = pixel_velocity( p, size );
            g_out[ p ] = float4( v, 0.0f );
            const float length_sq = dot( v.xy, v.xy );
            tile = merge_tiles( tile, float4( v.xy, length_sq, sqrt( length_sq ) ) );
        }
    }

    gs_tiles[ index ] = tile;
    GroupMemoryBarrierWithGroupSync();
    [unroll]
    for( uint stride = ne::shader::motion_blur_tile_threads * ne::shader::motion_blur_tile_threads / 2; stride > 0; stride >>= 1 )
    {
        if( index < stride )
        {
            gs_tiles[ index ] = merge_tiles( gs_tiles[ index ], gs_tiles[ index + stride ] );
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if( index == 0 )
    {
        const float4 result = gs_tiles[ 0 ];
        g_out_tiles[ group.xy ] = float4( result.xy, result.w, 0.0f );
    }
}

// ---- 2. 近傍のタイル ----

[numthreads( ne::shader::motion_blur_group_size, ne::shader::motion_blur_group_size, 1 )]
void motion_blur_neighbors_cs( uint3 id : SV_DispatchThreadID )
{
    const int2 count = int2( g_blur.tiles_x, g_blur.tiles_y );
    const int2 t = int2( id.xy );
    if( any( t >= count ) )
    {
        return;
    }
    Texture2D tiles = g_textures[ g_blur.tiles ];
    float2 longest = 0.0f;
    float longest_sq = 0.0f;
    float shortest = 1e30f;
    [unroll]
    for( int y = -1; y <= 1; ++y )
    {
        [unroll]
        for( int x = -1; x <= 1; ++x )
        {
            const float3 tile = tiles.Load( int3( clamp( t + int2( x, y ), 0, count - 1 ), 0 ) ).xyz;
            const float length_sq = dot( tile.xy, tile.xy );
            if( length_sq > longest_sq )
            {
                longest = tile.xy;
                longest_sq = length_sq;
            }
            shortest = min( shortest, tile.z );
        }
    }
    g_out[ t ] = float4( longest, shortest, 0.0f );
}

// ---- 3. ぼかす ----

// a が b より手前なら 1(1 / 深度は距離に比例するので、差は距離の割合で柔らかくする)
float soft_depth_compare( float a, float b )
{
    return saturate( 1.0f - ( a - b ) / ( 0.01f * min( a, b ) + 1e-4f ) );
}

// 動きの長さ length の点のぼかしが、距離 distance まで届く割合
float cone( float distance, float length )
{
    return saturate( 1.0f - distance / length );
}

float cylinder( float distance, float length )
{
    return 1.0f - smoothstep( 0.95f * length, 1.05f * length, distance );
}

[numthreads( ne::shader::motion_blur_group_size, ne::shader::motion_blur_group_size, 1 )]
void motion_blur_gather_cs( uint3 id : SV_DispatchThreadID )
{
    const int2 size = int2( g_blur.width, g_blur.height );
    const int2 p = int2( id.xy );
    if( any( p >= size ) )
    {
        return;
    }
    Texture2D color = g_textures[ g_blur.color ];
    const float3 center = color.Load( int3( p, 0 ) ).rgb;
    const float3 neighbor = g_textures[ g_blur.neighbors ].Load( int3( p / int( ne::shader::motion_blur_tile_size ), 0 ) ).xyz;
    const float2 direction = neighbor.xy;
    const float neighbor_length = length( direction );
    if( neighbor_length < 0.5f )
    {
        g_out[ p ] = float4( center, 1.0f );   // 止まっている
        return;
    }

    const uint samples = g_blur.samples;
    const float noise = ne_interleaved_gradient_noise( float2( p ), ne_view.frame_index ) - 0.5f;
    const float2 origin = float2( p ) + 0.5f;
    float3 sum;
    float total;
    if( neighbor.z > 0.9f * neighbor_length )
    {
        // 近傍の動きの長さがそろっている: 深度を見ずに、動きに沿って平均する
        const float2 inverse_size = 1.0f / float2( size );
        sum = center;
        total = 1.0f;
        for( uint i = 0; i < samples; ++i )
        {
            const float t = ( float( i ) + 0.5f + noise ) / float( samples ) * 2.0f - 1.0f;
            sum += color.SampleLevel( g_linear_clamp, ( origin + direction * t ) * inverse_size, 0.0f ).rgb;
            total += 1.0f;
        }
    }
    else
    {
        // 前後関係と動きの長さで重みを付ける
        Texture2D velocity = g_textures[ g_blur.velocity ];
        const float3 x = velocity.Load( int3( p, 0 ) ).xyz;
        const float x_length = max( length( x.xy ), 0.5f );
        total = 1.0f / x_length;
        sum = center * total;
        for( uint i = 0; i < samples; ++i )
        {
            const float t = ( float( i ) + 0.5f + noise ) / float( samples ) * 2.0f - 1.0f;
            const int2 q = clamp( int2( floor( origin + direction * t ) ), 0, size - 1 );
            const float distance = abs( t ) * neighbor_length;
            const float3 y = velocity.Load( int3( q, 0 ) ).xyz;
            const float y_length = max( length( y.xy ), 0.5f );
            const float foreground = soft_depth_compare( y.z, x.z );   // y が手前: y のぼかしが x に届く
            const float background = soft_depth_compare( x.z, y.z );   // y が奥: x のぼかしの中で y が見える
            const float weight = foreground * cone( distance, y_length ) + background * cone( distance, x_length ) +
                                 cylinder( distance, y_length ) * cylinder( distance, x_length ) * 2.0f;
            sum += color.Load( int3( q, 0 ) ).rgb * weight;
            total += weight;
        }
    }
    float3 result = sum / total;
    if( any( isnan( result ) ) || any( isinf( result ) ) )
    {
        result = center;
    }
    g_out[ p ] = float4( result, 1.0f );
}
