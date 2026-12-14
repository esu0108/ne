// ne.reflections のトレースの、画面内だけの形(cs_6_0。DXR を使わない: method = screen、または DXR 1.1 に対応しない GPU)。
// 本体は reflections_trace.hlsli
#define NE_REFLECTIONS_RAYTRACING 0
#define NE_REFLECTIONS_SCREEN 1
#include "reflections_trace.hlsli"

[numthreads( ne::shader::reflections_group_size, ne::shader::reflections_group_size, 1 )]
void reflections_screen_cs( uint3 id : SV_DispatchThreadID )
{
    trace_reflection( id.xy );
}
