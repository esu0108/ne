// ne.terrain_canopy: 樹冠による空の遮り。森の密度の覆い(地形の覆いの 1 枚)と、マスごとの樹冠の上端の高さから、
// 森の中の点に届く空の光(環境光のディフューズとスペキュラ)の割合を求め、ambient_occlusion に掛ける。
// 点の上にある葉の量 = 濃さ × 森の密度 × 点から樹冠の上端までの長さ(樹冠の厚みまで)。届く光はその指数(Beer-Lambert)で減る。
// 樹冠の上の葉はほとんど遮られず、中へ入るほど、地面に近いほど暗い。
// 植物は環境マップ・ライトプローブ・レイの反射に入らないので、そのままでは森の中も開けた空に照らされる(明るい空が映り込む)

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"
#include "ne/view.hlsli"

#include "interop/terrain.h"

ConstantBuffer<ne::shader::terrain_canopy_constants> g_canopy : register( b0, space0 );
ConstantBuffer<ne::shader::terrain_canopy_frame> g_canopy_frame : register( b1, space0 );
RWTexture2D<float> g_canopy_out : register( u0, space0 );

// マスの値(0〜255。1 マス 1 バイト、行は 4 バイトの倍数。範囲の外は 0)
float canopy_cell_byte( uint buffer, int2 c )
{
    if( c.x < 0 || c.y < 0 || c.x >= int( g_canopy.cells_x ) || c.y >= int( g_canopy.cells_z ) )
    {
        return 0.0f;
    }
    const uint pitch = ( g_canopy.cells_x + 3u ) & ~3u;
    const uint offset = uint( c.y ) * pitch + uint( c.x );
    const uint word = g_buffers[ buffer ].Load( offset & ~3u );
    return float( ( word >> ( ( offset & 3u ) * 8u ) ) & 0xFFu );
}

// ワールドの x, z のマスの値(0〜255。マスの真ん中の値を双線形で混ぜる。地形の覆いと同じ)
float canopy_cell_value( uint buffer, float2 xz )
{
    const float2 p = ( xz - g_canopy_frame.cell_origin ) / g_canopy_frame.cell_size - 0.5f;
    const int2 c = int2( floor( p ) );
    const float2 f = p - float2( c );
    const float a = canopy_cell_byte( buffer, c );
    const float b = canopy_cell_byte( buffer, c + int2( 1, 0 ) );
    const float d = canopy_cell_byte( buffer, c + int2( 0, 1 ) );
    const float e = canopy_cell_byte( buffer, c + int2( 1, 1 ) );
    return lerp( lerp( a, b, f.x ), lerp( d, e, f.x ), f.y );
}

// 樹冠の上端の、地面からの高さ(メートル)
float canopy_top( float2 xz )
{
    return g_canopy.canopy != ne::shader::invalid_index ? canopy_cell_value( g_canopy.canopy, xz ) * g_canopy_frame.canopy_unit
                                                        : g_canopy_frame.canopy_height;
}

float canopy_ground_sample( uint2 p )
{
    return asfloat( g_buffers[ g_canopy.heights ].Load( ( p.y * g_canopy.samples_x + p.x ) * 8u ) );
}

// 地面の高さ(サンプルを双線形で混ぜる。高さが無ければ 0)
float canopy_ground( float2 xz )
{
    if( g_canopy.heights == ne::shader::invalid_index || g_canopy.samples_x < 2u || g_canopy.samples_z < 2u )
    {
        return 0.0f;
    }
    const float2 last = float2( g_canopy.samples_x - 1u, g_canopy.samples_z - 1u );
    const float2 p = clamp( ( xz - g_canopy_frame.height_origin ) / g_canopy_frame.spacing, 0.0f, last );
    const uint2 i = min( uint2( p ), uint2( last ) - 1u );
    const float2 f = p - float2( i );
    const float a = lerp( canopy_ground_sample( i ), canopy_ground_sample( i + uint2( 1u, 0u ) ), f.x );
    const float b = lerp( canopy_ground_sample( i + uint2( 0u, 1u ) ), canopy_ground_sample( i + uint2( 1u, 1u ) ), f.x );
    return lerp( a, b, f.y );
}

[numthreads( ne::shader::terrain_canopy_group, ne::shader::terrain_canopy_group, 1 )]
void terrain_canopy_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_canopy.width || id.y >= g_canopy.height )
    {
        return;
    }
    const float ao = g_canopy.ao_in != ne::shader::invalid_index ? g_textures[ g_canopy.ao_in ].Load( int3( id.xy, 0 ) ).r : 1.0f;
    // 出力のピクセルの真ん中に当たる scene_depth のピクセル(AO が半分の解像度でもよい)
    const float2 uv = ( float2( id.xy ) + 0.5f ) / float2( g_canopy.width, g_canopy.height );
    const uint2 depth_pixel = min( uint2( uv * float2( g_canopy.depth_width, g_canopy.depth_height ) ),
                                   uint2( g_canopy.depth_width, g_canopy.depth_height ) - 1u );
    const float depth = g_textures[ g_canopy.depth ].Load( int3( depth_pixel, 0 ) ).r;
    if( depth <= 0.0f )
    {
        g_canopy_out[ id.xy ] = ao;   // 何も描かれていない(reversed-Z の遠方)
        return;
    }
    const float4 world = mul( ne_view.inverse_view_projection, float4( ne_uv_to_ndc( uv ), depth, 1.0f ) );
    const float3 position = world.xyz / world.w;
    const float cover = canopy_cell_value( g_canopy.cover, position.xz ) / 255.0f;
    // 点から樹冠の上端までの葉の中を通る長さ(樹冠の厚みまで。上端より上は 0)
    const float above = position.y - canopy_ground( position.xz );
    const float path = clamp( canopy_top( position.xz ) - above, 0.0f, g_canopy_frame.depth );
    float blocked = 1.0f - exp( -g_canopy_frame.density * cover * path );   // 葉に遮られる空の光の割合
    if( g_canopy_frame.fade_end > g_canopy_frame.fade_start )
    {
        // 遠くは木の間の地面が見えず、日の当たる樹冠の上の面が見える(遠くの森の地面は樹冠の色で塗る。terrain::cover_layer::far_color)
        blocked *= 1.0f - smoothstep( g_canopy_frame.fade_start, g_canopy_frame.fade_end, length( position - ne_view.camera_position ) );
    }
    g_canopy_out[ id.xy ] = ao * ( 1.0f - g_canopy_frame.strength * blocked );
}
