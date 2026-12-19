// ne.terrain_water: 水を描く前の scene_color をコピーする(水の下の景色として読む)

#include "ne/bindless.hlsli"

#include "interop/terrain.h"

ConstantBuffer<ne::shader::terrain_water_copy_constants> g_copy : register( b0, space0 );
RWTexture2D<float4> g_copy_out : register( u0, space0 );

[numthreads( ne::shader::terrain_water_copy_group, ne::shader::terrain_water_copy_group, 1 )]
void terrain_water_copy_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_copy.width || id.y >= g_copy.height )
    {
        return;
    }
    g_copy_out[ id.xy ] = g_textures[ g_copy.source ].Load( int3( id.xy, 0 ) );
}
