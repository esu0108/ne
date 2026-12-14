// ne.reflections のトレースの、DXR だけの形(raytrace、cs_6_5)。画面内を探すコードを入れないので、使うレジスタが少ない。
// 本体は reflections_trace.hlsli
#define NE_REFLECTIONS_RAYTRACING 1
#define NE_REFLECTIONS_SCREEN 0
#include "reflections_trace.hlsli"

[numthreads( ne::shader::reflections_group_size, ne::shader::reflections_group_size, 1 )]
void reflections_rays_cs( uint3 id : SV_DispatchThreadID )
{
    trace_reflection( id.xy );
}
