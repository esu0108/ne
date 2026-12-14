// ne.light_probes のベイクで、プローブから見えた面の放射輝度(キャプチャのピクセルシェーダーとレイで同じ):
//   自己発光 + 太陽 × 見え方(bake_shading.hlsli。キャプチャは影のマップ、レイは影のレイ)+ ディフューズ × 今のライトプローブ(無ければ環境光)。
// スペキュラの環境光は入れない(プローブはディフューズの照度だけを持つ)
#ifndef NE_LIGHT_PROBE_SHADING_HLSLI
#define NE_LIGHT_PROBE_SHADING_HLSLI

#include "ne/environment.hlsli"
#include "ne/light_probes.hlsli"

#include "bake_shading.hlsli"

// 自己発光と、間接光(今のライトプローブ。無い所は環境光)
float3 light_probe_indirect( ne::shader::bake_lighting lighting, ne_surface s, float3 position, float3 v )
{
    float3 irradiance = ne_ambient_irradiance( lighting.environment, s.normal );
    const ne_probe_irradiance probe = ne_sample_light_probes( lighting.light_probe_index, lighting.light_probes, position, s.normal, v );
    irradiance = lerp( irradiance, probe.irradiance, probe.weight );
    return s.emissive + ne_surface_diffuse( s ) * irradiance * s.ao;
}

#endif
