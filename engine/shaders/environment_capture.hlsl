// ne.environment_capture: scene_color(線形 HDR、露出をかける前)を float3 の並びにする(読み戻す前)

#include "ne/bindless.hlsli"

#include "interop/environment_capture.h"

ConstantBuffer<ne::shader::environment_capture_constants> g_capture : register( b0, space0 );
RWByteAddressBuffer g_out : register( u0, space0 );

[numthreads( ne::shader::environment_capture_group_size, ne::shader::environment_capture_group_size, 1 )]
void environment_capture_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_capture.width || id.y >= g_capture.height )
    {
        return;
    }
    const float3 color = g_textures[ g_capture.color ].Load( int3( id.xy, 0 ) ).rgb;
    g_out.Store3( ( id.y * g_capture.width + id.x ) * ne::shader::environment_capture_texel_bytes, asuint( color ) );
}
