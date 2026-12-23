// ベイクで当たった面を照らす光。DDGI(ddgi_capture.hlsl / ddgi_trace.hlsl)とライトマップ
// (lightmap_bake.hlsl)のベイクと、ne.ddgi / ne.lightmaps(features/bake_lighting.cpp の make_bake_lighting())が共有する
#ifndef NE_INTEROP_BAKE_LIGHTING_H
#define NE_INTEROP_BAKE_LIGHTING_H

#include "ne/interop/environment.h"
#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        struct bake_lighting
        {
            float3 light_direction;            // 太陽の光が進む向き
            uint   ddgi;                       // DDGI のベイクの 2 回目からの間接光(invalid_index なら環境光だけ。ライトマップは使わない)
            float3 light_illuminance;
            uint   ddgi_index;
            environment_light environment;     // 環境光(ディフューズと空。スペキュラは使わないので brdf_lut は invalid_index)
        };
        NE_SHADER_SIZE( bake_lighting, 224 );
    }
}

#endif
