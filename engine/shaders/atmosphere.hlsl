// ne.atmosphere: 空と大気(Hillaire 2020)。式は ne/interop/atmosphere.h(C++ と共有)、表の引き方は ne/atmosphere.hlsli。
//
//   atmosphere_transmittance_cs        透過率の表(大気が変わったとき)
//   atmosphere_multiple_scattering_cs  多重散乱の表(同じ。透過率の表を読む)
//   atmosphere_sky_view_cs             空の見え方の表(カメラの高さ・太陽の天頂角が変わったとき)
//   atmosphere_aerial_cs               空気遠近の表(同じ。向き 32×32 ごとに奥へ進み、32 枚の距離の板に書く)
//   atmosphere_apply_cs                描く: 何も描かれていない所は空と太陽の円盤、描かれた物には空気遠近

#include "ne/atmosphere.hlsli"
#include "ne/common.hlsli"
#include "ne/view.hlsli"

#include "interop/atmosphere_passes.h"

ConstantBuffer<ne::shader::atmosphere_constants> g_atmosphere : register( b0, space0 );
ConstantBuffer<ne::shader::atmosphere_frame> g_frame : register( b1, space0 );

RWTexture2D<float4> g_out : register( u0, space0 );

float2 texel_uv( uint2 texel, uint2 size )
{
    return ( float2( texel ) + 0.5f ) / float2( size );
}

// 真上が +Z の、太陽の天頂角の cos が sun_zenith_cos の太陽(表を作るときの向き)
float3 local_sun( float sun_zenith_cos )
{
    return float3( sqrt( saturate( 1.0f - sun_zenith_cos * sun_zenith_cos ) ), 0.0f, sun_zenith_cos );
}

[numthreads( ne::shader::atmosphere_group_size, ne::shader::atmosphere_group_size, 1 )]
void atmosphere_transmittance_cs( uint3 id : SV_DispatchThreadID )
{
    const uint2 size = uint2( ne::shader::atmosphere::transmittance_width, ne::shader::atmosphere::transmittance_height );
    if( any( id.xy >= size ) )
    {
        return;
    }
    const float2 r_mu = ne::shader::atmosphere::transmittance_r_mu( g_frame.sky, texel_uv( id.xy, size ) );
    g_out[ id.xy ] = float4( ne::shader::atmosphere::march_transmittance( g_frame.sky, r_mu.x, r_mu.y ), 1.0f );
}

// 多重散乱の表(式は ne::shader::atmosphere::multiple_scattering_at())
[numthreads( ne::shader::atmosphere_group_size, ne::shader::atmosphere_group_size, 1 )]
void atmosphere_multiple_scattering_cs( uint3 id : SV_DispatchThreadID )
{
    const uint n = ne::shader::atmosphere::multiple_scattering_size;
    if( any( id.xy >= n ) )
    {
        return;
    }
    const ne_atmosphere_transmittance_lut lut = ne_make_atmosphere_transmittance_lut( g_atmosphere.transmittance );
    g_out[ id.xy ] = float4( ne::shader::atmosphere::multiple_scattering_at( g_frame.sky, lut, texel_uv( id.xy, uint2( n, n ) ) ), 1.0f );
}

[numthreads( ne::shader::atmosphere_group_size, ne::shader::atmosphere_group_size, 1 )]
void atmosphere_sky_view_cs( uint3 id : SV_DispatchThreadID )
{
    const uint2 size = uint2( ne::shader::atmosphere::sky_view_width, ne::shader::atmosphere::sky_view_height );
    if( any( id.xy >= size ) )
    {
        return;
    }
    const ne::shader::atmosphere::parameters a = g_frame.sky;
    const ne::shader::atmosphere::sky_angles angles = ne::shader::atmosphere::sky_view_angles( a, g_frame.lut_view_height, texel_uv( id.xy, size ) );
    const ne_atmosphere_luts luts = ne_make_atmosphere_luts( g_atmosphere.transmittance, g_atmosphere.multiple_scattering );
    const float3 luminance = ne::shader::atmosphere::sky_luminance( a, luts, g_frame.lut_view_height, g_frame.lut_sun_zenith_cos, angles );
    g_out[ id.xy ] = float4( luminance, 1.0f );
}

// 向き(方位 id.x、天頂角 id.y)ごとに、カメラの高さから奥へ進み、距離の板ごとにそこまでの散乱と透過率を書く
[numthreads( ne::shader::atmosphere_group_size, ne::shader::atmosphere_group_size, 1 )]
void atmosphere_aerial_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= ne::shader::atmosphere::aerial_azimuths || id.y >= ne::shader::atmosphere::aerial_zeniths )
    {
        return;
    }
    const ne::shader::atmosphere::parameters a = g_frame.sky;
    const ne::shader::atmosphere::sky_angles angles = ne::shader::atmosphere::aerial_angles( id.x, id.y );
    const float view_zenith_sin = sqrt( saturate( 1.0f - angles.view_zenith_cos * angles.view_zenith_cos ) );
    const float3 direction = float3( view_zenith_sin * angles.light_view_cos,
                                     view_zenith_sin * sqrt( saturate( 1.0f - angles.light_view_cos * angles.light_view_cos ) ), angles.view_zenith_cos );
    const float3 sun = local_sun( g_frame.lut_sun_zenith_cos );
    const float lowest = a.bottom_radius + ne::shader::atmosphere::ground_offset;
    const float3 origin = float3( 0.0f, 0.0f, clamp( g_frame.lut_view_height, lowest, a.top_radius - ne::shader::atmosphere::ground_offset ) );
    const ne_atmosphere_luts luts = ne_make_atmosphere_luts( g_atmosphere.transmittance, g_atmosphere.multiple_scattering );
    const float cos_theta = dot( sun, direction );

    static const uint sub_steps = 2;
    ne::shader::atmosphere::march state = ne::shader::atmosphere::begin_march();
    float previous = 0.0f;
    for( uint slice = 0; slice < ne::shader::atmosphere::aerial_slices; ++slice )
    {
        const float distance = ne::shader::atmosphere::aerial_slice_distance( slice, g_frame.aerial_distance );
        const float dt = ( distance - previous ) / float( sub_steps );
        for( uint s = 0; s < sub_steps; ++s )
        {
            float3 p = origin + direction * ( previous + ( float( s ) + 0.5f ) * dt );
            const float r = length( p );
            p *= max( r, lowest ) / r;   // 地面の下へは潜らない(地面より手前の物にしか使わない)
            state = ne::shader::atmosphere::march_step( a, luts, state, p, dt, sun, cos_theta, true );
        }
        previous = distance;
        const uint2 tile = uint2( slice % ne::shader::atmosphere::aerial_columns, slice / ne::shader::atmosphere::aerial_columns );
        const uint2 texel = tile * uint2( ne::shader::atmosphere::aerial_azimuths, ne::shader::atmosphere::aerial_zeniths ) + id.xy;
        g_out[ texel ] = float4( state.luminance, dot( state.throughput, float3( 1.0f, 1.0f, 1.0f ) / 3.0f ) );
    }
}

// 空気遠近の表の板 slice(整数)の、板の中の uv(0〜1)の値
float4 sample_aerial_slice( uint slice, float2 tile_uv )
{
    const float2 atlas_size = float2( ne::shader::atmosphere::aerial_width, ne::shader::atmosphere::aerial_height );
    const float2 tile_size = float2( ne::shader::atmosphere::aerial_azimuths, ne::shader::atmosphere::aerial_zeniths );
    const float2 tile = float2( slice % ne::shader::atmosphere::aerial_columns, slice / ne::shader::atmosphere::aerial_columns );
    return g_textures[ g_atmosphere.aerial ].SampleLevel( g_linear_clamp, ( tile + tile_uv ) * tile_size / atlas_size, 0.0f );
}

// 距離 distance(km)の空気遠近: rgb = 散乱して届く光(照度 1 あたり)、a = 透過率
float4 aerial_perspective( float2 tile_uv, float distance )
{
    const float slice = ne::shader::atmosphere::aerial_slice( distance, g_frame.aerial_distance );
    if( slice < 0.0f )
    {
        return lerp( float4( 0.0f, 0.0f, 0.0f, 1.0f ), sample_aerial_slice( 0, tile_uv ), slice + 1.0f );   // 一番手前の板より手前
    }
    const uint last = ne::shader::atmosphere::aerial_slices - 1;
    const uint s0 = min( uint( slice ), last );
    const uint s1 = min( s0 + 1, last );
    return lerp( sample_aerial_slice( s0, tile_uv ), sample_aerial_slice( s1, tile_uv ), saturate( slice - float( s0 ) ) );
}

[numthreads( ne::shader::atmosphere_group_size, ne::shader::atmosphere_group_size, 1 )]
void atmosphere_apply_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_atmosphere.width || id.y >= g_atmosphere.height )
    {
        return;
    }
    const ne::shader::atmosphere::parameters a = g_frame.sky;
    const int2 pixel = int2( id.xy );
    const float4 base = g_textures[ g_atmosphere.color ].Load( int3( pixel, 0 ) );
    const float depth = g_textures[ g_atmosphere.depth ].Load( int3( pixel, 0 ) ).r;
    const float2 ndc = ne_uv_to_ndc( ( float2( id.xy ) + 0.5f ) / float2( g_atmosphere.width, g_atmosphere.height ) );
    const float3 up = normalize( g_frame.camera_atmosphere );
    const float3 sun = g_frame.sun_direction;

    if( depth <= 0.0f )   // 何も描かれていない(reversed-Z の遠方): 空と太陽の円盤
    {
        const float4 near_point = mul( ne_view.inverse_view_projection, float4( ndc, 1.0f, 1.0f ) );
        const float3 direction = normalize( near_point.xyz / near_point.w - ne_view.camera_position );
        const ne::shader::atmosphere::sky_angles angles = ne::shader::atmosphere::view_angles( up, sun, direction );
        // 地面に当たるかは表を作った高さの地平線で決める(表の上半分・下半分の境と同じ)
        const bool ground = ne::shader::atmosphere::hits_ground( a, g_frame.lut_view_height, angles.view_zenith_cos );
        const float2 uv = ne::shader::atmosphere::sky_view_uv( a, ground, angles.view_zenith_cos, angles.light_view_cos, g_frame.lut_view_height );
        float3 luminance = g_textures[ g_atmosphere.sky_view ].SampleLevel( g_linear_clamp, uv, 0.0f ).rgb;
        if( !ground && dot( direction, sun ) > g_frame.sun_cos_radius )
        {
            luminance += ne_atmosphere_sample_transmittance( g_atmosphere.transmittance, a, g_frame.lut_view_height, dot( up, sun ) ) *
                         g_frame.sun_disk_scale;
        }
        g_out[ pixel ] = float4( luminance * g_frame.sun_illuminance, base.a );
        return;
    }
    if( g_frame.aerial_enabled == 0 )
    {
        g_out[ pixel ] = base;
        return;
    }
    const float4 world = mul( ne_view.inverse_view_projection, float4( ndc, depth, 1.0f ) );
    const float3 to_point = world.xyz / world.w - ne_view.camera_position;
    const float distance = length( to_point );
    const ne::shader::atmosphere::sky_angles angles = ne::shader::atmosphere::view_angles( up, sun, to_point / max( distance, 1e-6f ) );
    const float4 aerial = aerial_perspective( ne::shader::atmosphere::aerial_uv( angles.view_zenith_cos, angles.light_view_cos ), distance * 0.001f );
    g_out[ pixel ] = float4( base.rgb * aerial.a + aerial.rgb * g_frame.sun_illuminance, base.a );
}
