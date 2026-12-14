// 平行光源のカスケードシャドウ(スロット shadow_cascades / directional_shadow)を読む。
// バッファの並びは ne/interop/shadow_cascades.h(C++ と共有する)。
#ifndef NE_SHADOW_HLSLI
#define NE_SHADOW_HLSLI

#include "ne/bindless.hlsli"
#include "ne/common.hlsli"
#include "ne/interop/shadow_cascades.h"
#include "ne/shadow_pcf.hlsli"

ne::shader::shadow_header ne_load_shadow_header( ByteAddressBuffer cascades )
{
    return cascades.Load<ne::shader::shadow_header>( 0 );
}

ne::shader::shadow_cascade ne_load_shadow_cascade( ByteAddressBuffer cascades, uint index )
{
    return cascades.Load<ne::shader::shadow_cascade>( sizeof( ne::shader::shadow_header ) + index * sizeof( ne::shader::shadow_cascade ) );
}

float ne_sample_cascade( ByteAddressBuffer cascades, Texture2DArray map, uint index, ne::shader::shadow_header h,
                         float3 position, float3 normal, float resolution )
{
    const ne::shader::shadow_cascade cascade = ne_load_shadow_cascade( cascades, index );
    // 法線方向に数テクセルずらして、自己の影(シャドウアクネ)を抑える
    const float3 p = position + normal * ( cascade.texel_size * h.normal_offset );
    const float4 clip = mul( cascade.view_projection, float4( p, 1.0f ) );
    return ne_shadow_pcf( map, ne_ndc_to_uv( clip.xy ), index, clip.z, 1.0f / resolution );   // 正射影なので w は 1
}

// view_depth の入るカスケード(区間の始まりと終わりも)。h.count > 0 のときだけ呼ぶ
uint ne_shadow_cascade_index( ByteAddressBuffer cascades, ne::shader::shadow_header h, float view_depth, out float split_near, out float split_far )
{
    uint index = 0;
    split_near = 0.0f;
    split_far = 0.0f;
    [loop] for( ; index < h.count; ++index )
    {
        const ne::shader::shadow_cascade cascade = ne_load_shadow_cascade( cascades, index );
        split_far = cascade.split_far;
        split_near = cascade.split_near;
        if( view_depth < split_far )
        {
            break;
        }
    }
    return min( index, h.count - 1 );
}

// view_depth はカメラの前方向の距離。影の外(距離の外・カスケードが無い)は 1
float ne_directional_shadow( uint cascades_index, uint map_index, float3 position, float3 normal, float view_depth )
{
    if( cascades_index == ne::shader::invalid_index || map_index == ne::shader::invalid_index )
    {
        return 1.0f;
    }
    ByteAddressBuffer cascades = g_buffers[ cascades_index ];
    Texture2DArray map = g_texture_arrays[ map_index ];
    const ne::shader::shadow_header h = ne_load_shadow_header( cascades );
    if( h.count == 0 || view_depth >= h.distance )
    {
        return 1.0f;
    }
    uint w, hgt, slices;
    map.GetDimensions( w, hgt, slices );
    const float resolution = float( w );

    float split_near;
    float split_far;
    const uint index = ne_shadow_cascade_index( cascades, h, view_depth, split_near, split_far );

    float shadow = ne_sample_cascade( cascades, map, index, h, position, normal, resolution );

    // カスケードの終わり近くは、次のカスケード(最後なら影なし)と混ぜて境目を目立たなくする
    const float blend_width = ( split_far - split_near ) * h.blend_ratio;
    const float t = saturate( ( view_depth - ( split_far - blend_width ) ) / max( blend_width, 1e-4f ) );
    if( t > 0.0f )
    {
        const float next = index + 1 < h.count ? ne_sample_cascade( cascades, map, index + 1, h, position, normal, resolution )
                                               : 1.0f;
        shadow = lerp( shadow, next, t );
    }
    return shadow;
}

#endif
