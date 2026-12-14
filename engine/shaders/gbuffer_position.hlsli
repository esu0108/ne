// 深度のプリパス(gbuffer_depth.hlsl)と GBuffer(gbuffer.hlsl)のラスタライズの位置。
// GBuffer は深度が等しいピクセルだけを描くので、2 つのパスで同じ値になるよう同じ計算にし、precise で順番を固定する
#ifndef NE_GBUFFER_POSITION_HLSLI
#define NE_GBUFFER_POSITION_HLSLI

#include "ne/gpu_scene.hlsli"

float4 gbuffer_clip_position( float4x4 view_projection, ne::shader::instance instance, float3 position )
{
    precise const float4 world = float4( ne_transform_point( instance, position ), 1.0f );
    precise const float4 clip = mul( view_projection, world );
    return clip;
}

#endif
