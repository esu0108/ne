// ne.terrain_water: 水底の光の網(コースティクス)のテクスチャを作る。
// 水面の点を、太陽の光が屈折して進む向きに水底へ写し、届いた光を数える(光の量を保つ。光が集まった先の細い網も出る)。
// - terrain_caustics_shifts_cs: 水面の格子の点ごとに、波の傾きで光が横へずれる量(1 m 沈む間)を 1 回だけ求める。波を全部足すのは重く、
//   描くときに求めると、同じ点を共有する三角形(6 つ)と水深(4 つ)の数だけやり直すことになる
// - terrain_caustics_vs / ps: 水面の格子の頂点を水底の位置へ動かして描く。ピクセルの明るさ = 元の面積 ÷ 写った先の面積。
//   重なった所(光が交わった先)は加算で足す。インスタンス i は水深 terrain_caustics_first_depth × 2^i で、色の i 番目の成分に書く
// - terrain_caustics_use_cs: その前に、網が見える画素(手前の物に隠れず、1 ピクセルの幅が網の消える幅より細かい水面)があるかを調べ、
//   あるときだけ描く数を入れる(遠い水だけのフレームは網を作らない)
// - terrain_caustics_mips_cs: 描いた結果を mip 付きのテクスチャへ写し、小さい mip は元の平均で作る(遠くから見ても光の量が変わらない)
// 波は、水面の波を繰り返しに合わせた表(terrain_caustics_frame::waves。C++ の terrain::caustics_waves())。位置は、太陽がまっすぐ屈折して
// 届く向きに沿って水面へ戻したもの(読む側 terrain_water.hlsl が同じだけ戻す)

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"
#include "ne/view.hlsli"

#include "interop/terrain.h"

#include "terrain_waves.hlsli"

ConstantBuffer<ne::shader::terrain_caustics_mips_constants> g_mips : register( b0, space0 );   // mips だけ
ConstantBuffer<ne::shader::terrain_caustics_use_constants> g_use : register( b0, space0 );      // use だけ
ConstantBuffer<ne::shader::terrain_caustics_frame> g_caustics : register( b1, space0 );        // shifts・vs / ps だけ

struct caustics_vs_output
{
    float4 position : SV_Position;
    float2 surface  : SURFACE0;                  // 水面の位置(テクセルの単位)
    nointerpolation uint slice : SLICE0;
};

// 水面の傾き(繰り返しに合わせた波の表)
float2 caustics_slope( float2 xz )
{
    float2 slope = float2( 0.0f, 0.0f );
    for( uint i = 0; i < g_caustics.wave_count; ++i )
    {
        slope += terrain_wave_slope( g_caustics.waves[ i ], xz, g_caustics.time );
    }
    return slope;
}

// 水の中へ入った光が、1 m 沈む間に水平に進む距離
float2 caustics_run( float3 n )
{
    const float3 bent = refract( -g_caustics.sun_direction, n, ne::shader::terrain_water_eta );
    return bent.xz / max( -bent.y, 0.05f );
}

RWByteAddressBuffer g_out_shifts : register( u0, space0 );

// 格子の点 c の、水面の位置(メートル)。格子は繰り返しの 1 つ分より margin マスずつ広い(隣の繰り返しから入ってくる光)
float2 caustics_surface( uint2 c ) { return ( float2( c ) - float( g_caustics.margin ) ) * g_caustics.step; }

// 格子の点 c の、表の中の位置(バイト)。点は 1 行に grid + 1 個
uint caustics_shift_address( uint2 c ) { return ( c.y * ( g_caustics.grid + 1u ) + c.x ) * 8u; }

[numthreads( ne::shader::terrain_caustics_group, ne::shader::terrain_caustics_group, 1 )]
void terrain_caustics_shifts_cs( uint3 id : SV_DispatchThreadID )
{
    if( any( id.xy > g_caustics.grid ) )
    {
        return;
    }
    const float2 slope = caustics_slope( caustics_surface( id.xy ) );
    const float2 shift = caustics_run( normalize( float3( -slope.x, 1.0f, -slope.y ) ) ) - caustics_run( float3( 0.0f, 1.0f, 0.0f ) );
    g_out_shifts.Store2( caustics_shift_address( id.xy ), asuint( shift ) );
}

caustics_vs_output terrain_caustics_vs( uint vertex_id : SV_VertexID, uint instance_id : SV_InstanceID )
{
    static const uint2 corners[ 6 ] = { uint2( 0, 0 ), uint2( 1, 0 ), uint2( 0, 1 ), uint2( 0, 1 ), uint2( 1, 0 ), uint2( 1, 1 ) };
    const uint cell = vertex_id / 6u;
    const uint2 c = uint2( cell % g_caustics.grid, cell / g_caustics.grid ) + corners[ vertex_id % 6u ];
    const float2 surface = caustics_surface( c );
    const float depth = ne::shader::terrain_caustics_first_depth * float( 1u << instance_id );
    const float2 bed = surface + depth * asfloat( g_buffers[ g_caustics.shifts ].Load2( caustics_shift_address( c ) ) );
    const float2 uv = bed / g_caustics.size;
    caustics_vs_output output;
    output.position = float4( uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 0.5f, 1.0f );
    output.surface = surface * ( g_caustics.resolution / g_caustics.size );
    output.slice = instance_id;
    return output;
}

float4 terrain_caustics_ps( caustics_vs_output input ) : SV_Target0
{
    // 元の面積 ÷ 写った先の面積(写った先はピクセルの単位なので、水面の位置の変わり方の行列式)。光が 1 点に集まる所は上限で抑える
    const float2 sx = ddx( input.surface );
    const float2 sy = ddy( input.surface );
    const float light = min( abs( sx.x * sy.y - sx.y * sy.x ), ne::shader::terrain_caustics_max_light );
    float4 color = float4( 0.0f, 0.0f, 0.0f, 0.0f );
    color[ input.slice ] = light;
    return color;
}

RWTexture2D<float4> g_mip0 : register( u0, space0 );
RWTexture2D<float4> g_mip1 : register( u1, space0 );
RWTexture2D<float4> g_mip2 : register( u2, space0 );
RWTexture2D<float4> g_mip3 : register( u3, space0 );
RWTexture2D<float4> g_mip4 : register( u4, space0 );
RWTexture2D<float4> g_mip5 : register( u5, space0 );

// 描いた結果の、p から size × size の平均
float4 caustics_average( uint2 p, uint size )
{
    float4 sum = float4( 0.0f, 0.0f, 0.0f, 0.0f );
    for( uint y = 0; y < size; ++y )
    {
        for( uint x = 0; x < size; ++x )
        {
            sum += g_textures[ g_mips.source ].Load( int3( p + uint2( x, y ), 0 ) );
        }
    }
    return sum / float( size * size );
}

// 一辺は 32 の倍数(mip 5 まで割り切れる)
[numthreads( ne::shader::terrain_caustics_group, ne::shader::terrain_caustics_group, 1 )]
void terrain_caustics_mips_cs( uint3 id : SV_DispatchThreadID )
{
    const uint2 p = id.xy;
    if( p.x >= g_mips.resolution || p.y >= g_mips.resolution )
    {
        return;
    }
    g_mip0[ p ] = g_textures[ g_mips.source ].Load( int3( p, 0 ) );
    if( ( ( p.x | p.y ) & 1u ) == 0u )
    {
        g_mip1[ p / 2u ] = caustics_average( p, 2u );
    }
    if( ( ( p.x | p.y ) & 3u ) == 0u )
    {
        g_mip2[ p / 4u ] = caustics_average( p, 4u );
    }
    if( ( ( p.x | p.y ) & 7u ) == 0u )
    {
        g_mip3[ p / 8u ] = caustics_average( p, 8u );
    }
    if( ( ( p.x | p.y ) & 15u ) == 0u )
    {
        g_mip4[ p / 16u ] = caustics_average( p, 16u );
    }
    if( ( ( p.x | p.y ) & 31u ) == 0u )
    {
        g_mip5[ p / 32u ] = caustics_average( p, 32u );
    }
}

// ---- 見える画素があるか ----

RWByteAddressBuffer g_out_use : register( u0, space0 );

groupshared uint g_group_visible;

// 水面の深度(半分の解像度)のピクセル p のワールドの位置。水面が無ければ false
bool use_surface( int2 p, out float3 world )
{
    const float depth = g_textures[ g_use.guide ].Load( int3( p, 0 ) ).r;
    const float2 uv = ( float2( p ) + 0.5f ) / float2( g_use.width, g_use.height );
    world = depth > 0.0f ? ne_view_position( uv, ne_view.near_plane / depth ) : float3( 0.0f, 0.0f, 0.0f );
    return depth > 0.0f;
}

// 画面で隣へ動いたときの、水面の x, z の動き(元の解像度の 1 ピクセルの分の大きさ)。水面を平らとみなした値と、隣の点との差の小さいほう
// (水面のシェーダーが測る幅より大きくしない。坂の水面は隣の点、水面の切れ目は平らな値が合う)
float2 use_step( int2 p, int2 offset, float3 world )
{
    const float2 full = float2( g_use.full_width, g_use.full_height );
    const float2 uv = ( float2( p ) + 0.5f ) / float2( g_use.width, g_use.height ) + float2( offset ) / full;
    const float3 ray = ne_view_ray( uv );
    const float drop = world.y - ne_view.camera_position.y;
    float2 move = float2( 1.0e6f, 1.0e6f );   // 地平線
    if( ray.y * drop > 0.0f )
    {
        move = abs( ne_view.camera_position.xz + ray.xz * ( drop / ray.y ) - world.xz );
    }
    float3 neighbor;
    if( all( p + offset < int2( g_use.width, g_use.height ) ) && use_surface( p + offset, neighbor ) )
    {
        const float2 half_move = 0.5f * abs( neighbor.xz - world.xz );   // 半分の解像度の隣は 2 ピクセル先
        move = dot( half_move, half_move ) < dot( move, move ) ? half_move : move;
    }
    return move;
}

bool caustics_visible( int2 p )
{
    float3 world;
    if( !use_surface( p, world ) )
    {
        return false;
    }
    // 手前の物か地面に隠れている。乾いた所の水面は地面のすぐ下(3 cm〜)にあるので、差に余裕は見ない。平らな面の深度(near ÷ 距離)は
    // 画面の上で 1 次式なので、双線形で読めば、半分の解像度のピクセルの真ん中の深度になる
    const float2 uv = ( float2( p ) + 0.5f ) / float2( g_use.width, g_use.height );
    const float scene = g_textures[ g_use.depth ].SampleLevel( g_linear_clamp, uv, 0.0f ).r;
    if( g_textures[ g_use.guide ].Load( int3( p, 0 ) ).r <= scene )
    {
        return false;
    }
    // 水面のシェーダーの footprint と同じ測り方。境目では余裕を見る
    const float footprint = length( use_step( p, int2( 1, 0 ), world ) + use_step( p, int2( 0, 1 ), world ) );
    return footprint < g_use.vanish * 1.1f;
}

[numthreads( ne::shader::terrain_caustics_group, ne::shader::terrain_caustics_group, 1 )]
void terrain_caustics_use_cs( uint3 id : SV_DispatchThreadID, uint index : SV_GroupIndex )
{
    if( index == 0u )
    {
        g_group_visible = 0u;
    }
    GroupMemoryBarrierWithGroupSync();
    if( id.x < g_use.width && id.y < g_use.height && caustics_visible( int2( id.xy ) ) )
    {
        InterlockedOr( g_group_visible, 1u );
    }
    GroupMemoryBarrierWithGroupSync();
    if( index == 0u && g_group_visible != 0u )
    {
        // どのグループも同じ値を書くので、順番はどうでもよい
        g_out_use.Store4( 0u, uint4( g_use.vertices, ne::shader::terrain_caustics_slices, 0u, 0u ) );
        g_out_use.Store4( 16u, uint4( g_use.groups, g_use.groups, 1u, 1u ) );
        g_out_use.Store3( 32u, uint3( g_use.shift_groups, g_use.shift_groups, 1u ) );
    }
}
