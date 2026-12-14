// 点光源・スポットライトの影(スロット local_shadows / local_shadow_atlas)を読む。
// バッファの並びは ne/interop/local_shadows.h(C++ と共有する)。
#ifndef NE_LOCAL_SHADOWS_HLSLI
#define NE_LOCAL_SHADOWS_HLSLI

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"
#include "ne/interop/local_shadows.h"
#include "ne/shadow_pcf.hlsli"

// キューブの面(+X, −X, +Y, −Y, +Z, −Z)。d は光から見た向き
uint ne_cube_face( float3 d )
{
    const float3 a = abs( d );
    if( a.x >= a.y && a.x >= a.z )
    {
        return d.x > 0.0f ? 0u : 1u;
    }
    if( a.y >= a.z )
    {
        return d.y > 0.0f ? 2u : 3u;
    }
    return d.z > 0.0f ? 4u : 5u;
}

// 1 が光が当たる。shadows_index / atlas_index が invalid_index か、光に影が無ければ 1
float ne_local_shadow( uint shadows_index, uint atlas_index, uint light_index, float3 light_position, float3 position, float3 normal )
{
    if( shadows_index == ne::shader::invalid_index || atlas_index == ne::shader::invalid_index )
    {
        return 1.0f;
    }
    ByteAddressBuffer shadows = g_buffers[ shadows_index ];
    const uint entry = shadows.Load( ne::shader::local_shadow_lights_offset + light_index * 4 );
    if( entry == ne::shader::invalid_index )
    {
        return 1.0f;
    }
    const float3 to_position = position - light_position;
    uint face_index = entry & ~ne::shader::local_shadow_cube;
    if( ( entry & ne::shader::local_shadow_cube ) != 0 )
    {
        face_index += ne_cube_face( to_position );
    }
    const ne::shader::local_shadow_face face =
        shadows.Load<ne::shader::local_shadow_face>( ne::shader::local_shadow_faces_offset + face_index * sizeof( ne::shader::local_shadow_face ) );
    if( face.ready == 0 )
    {
        return 1.0f;
    }
    const ne::shader::local_shadow_header h = shadows.Load<ne::shader::local_shadow_header>( 0 );

    // 法線方向に数テクセルずらす(テクセルの大きさは光からの距離に比例する)
    const float3 p = position + normal * ( face.texel_size * length( to_position ) * h.normal_offset );
    const float4 clip = mul( face.view_projection, float4( p, 1.0f ) );
    if( clip.w <= 0.0f )
    {
        return 1.0f;
    }
    const float3 ndc = clip.xyz / clip.w;
    const float2 local_uv = ne_ndc_to_uv( ndc.xy );
    // 面の外(スポットの円錐の外など)は面の端に寄せる。PCF が隣の区画を読まないよう、端から 1.5 テクセル内側に収める
    const float2 lo = face.rect.xy + h.atlas_texel * 1.5f;
    const float2 hi = face.rect.xy + face.rect.zw - h.atlas_texel * 1.5f;
    const float2 uv = clamp( face.rect.xy + saturate( local_uv ) * face.rect.zw, lo, hi );

    return ne_shadow_pcf( g_textures[ atlas_index ], uv, ndc.z, h.atlas_texel );
}

#endif
