// レイで当たった面の太陽の光(影はレイで確認する)。ライトプローブのレイのベイク・ライトマップのベイク・ne.reflections が共有する(cs_6_5)
#ifndef NE_BAKE_RAY_SHADING_HLSLI
#define NE_BAKE_RAY_SHADING_HLSLI

#include "ne/raytracing.hlsli"

#include "bake_shading.hlsli"

// 当たった面 surface_hit が v の向きへ返す太陽の光。面が太陽を向いていれば影のレイを 1 本飛ばす(mask のインスタンスに当てる)
float3 bake_traced_sun_light( ne::shader::raytracing_scene scene, ne::shader::bake_lighting lighting, ne_hit_point surface_hit, float3 v,
                              uint mask )
{
    const float3 direct = bake_sun_light( lighting, surface_hit.surface, v );
    if( all( direct <= 0.0f ) )
    {
        return direct;
    }
    RayDesc shadow;
    shadow.Origin = ne_offset_ray( surface_hit.position, surface_hit.geometric_normal );
    shadow.Direction = -lighting.light_direction;
    shadow.TMin = 0.0f;
    shadow.TMax = 1e30f;
    return ne_trace_any( scene, shadow, mask ) ? float3( 0.0f, 0.0f, 0.0f ) : direct;
}

#endif
