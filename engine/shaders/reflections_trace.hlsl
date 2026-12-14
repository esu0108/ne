// ne.reflections のトレース(hybrid: 画面内を探し、見つからなければ DXR 1.1 のインラインのレイ、cs_6_5)。本体は reflections_trace.hlsli
#define NE_REFLECTIONS_RAYTRACING 1
#define NE_REFLECTIONS_SCREEN 1
#include "reflections_trace.hlsli"

[numthreads( ne::shader::reflections_group_size, ne::shader::reflections_group_size, 1 )]
void reflections_trace_cs( uint3 id : SV_DispatchThreadID )
{
    trace_reflection( id.xy );
}
