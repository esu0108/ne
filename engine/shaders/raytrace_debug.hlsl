// ne.debug.raytrace: カメラから 1 ピクセル 1 本のレイをシーンの TLAS に飛ばし、当たった面を描く(cs_6_5)。
// GBuffer と同じ形・色に見えれば、加速構造と当たった面の読み方(ne/raytracing.hlsli)が合っている

#include "ne/common.hlsli"
#include "ne/raytracing.hlsli"
#include "ne/view.hlsli"

#include "interop/raytrace_debug.h"

ConstantBuffer<ne::shader::raytrace_debug_constants> g_constants : register( b0, space0 );

RWTexture2D<float4> g_out : register( u0, space0 );

[numthreads( ne::shader::raytrace_debug_group_size, ne::shader::raytrace_debug_group_size, 1 )]
void debug_raytrace_cs( uint3 id : SV_DispatchThreadID )
{
    if( id.x >= g_constants.width || id.y >= g_constants.height )
    {
        return;
    }
    const float2 ndc = ne_uv_to_ndc( ( float2( id.xy ) + 0.5f ) / float2( g_constants.width, g_constants.height ) );
    const float4 near_point = mul( ne_view.inverse_unjittered_view_projection, float4( ndc, 1.0f, 1.0f ) );   // reversed-Z: 近い面は 1

    RayDesc ray;
    ray.Origin = ne_view.camera_position;
    ray.Direction = normalize( near_point.xyz / near_point.w - ne_view.camera_position );
    ray.TMin = 0.0f;
    ray.TMax = 1e30f;

    const ne_ray_hit hit = ne_trace_closest( g_constants.scene, ray, ne::shader::raytracing_mask_all );
    if( !hit.hit )
    {
        g_out[ id.xy ] = float4( 0.02f, 0.02f, 0.03f, 1.0f );
        return;
    }
    const ne_hit_point surface_hit = ne_hit_surface( g_constants.scene, hit, ray, 0.0f, ne_view.pixel_spread );
    const float facing = saturate( dot( surface_hit.surface.normal, -ray.Direction ) );
    if( g_constants.mode == ne::shader::raytrace_debug_faces )
    {
        const float3 color = hit.front_face ? float3( 0.1f, 0.8f, 0.2f ) : float3( 0.9f, 0.15f, 0.1f );
        g_out[ id.xy ] = float4( color * ( 0.3f + 0.7f * facing ), 1.0f );
        return;
    }
    g_out[ id.xy ] = float4( surface_hit.surface.base_color * ( 0.15f + 0.85f * facing ) + surface_hit.surface.emissive, 1.0f );
}
