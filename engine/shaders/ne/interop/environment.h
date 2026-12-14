// 環境光(IBL か半球の色)の定数。C++(render/features/lighting_common.h の make_environment_light())が作り、
// シェーダー(ne/environment.hlsli の ne_environment_radiance() / ne_ambient_irradiance() など)が読む。
// 光を求める機能(ne.lighting、ne.forward、マテリアルとメッシュの確認)とベイク(bake_lighting。ライトプローブ・ライトマップ)が
// 定数バッファにそのまま入れる(16 バイトの境界に置く)
#ifndef NE_INTEROP_ENVIRONMENT_H
#define NE_INTEROP_ENVIRONMENT_H

#include "ne/interop/sh.h"
#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        struct environment_light
        {
            float3 sky_ambient;      // 半球の上からの放射輝度(環境が無いとき)
            uint   cube;             // 環境のキューブマップ(g_cube_textures)。invalid_index なら半球の色
            float3 ground_ambient;   // 半球の下からの放射輝度
            uint   brdf_lut;         // スペキュラの BRDF の表(g_textures。ne/asset/brdf_lut_format.h)。スペキュラを求めないなら invalid_index
            float2 rotation;         // 環境の Y 軸の周りの回転の cos、sin
            float  intensity;        // ディフューズ・スペキュラに掛ける
            float  max_mip;          // キューブマップの mip の数 − 1(roughness 1 の mip)
            float4 sh[ sh9_count ];  // 照度 ÷ π の SH(rgb。基底は ne/interop/sh.h)
        };
        NE_SHADER_SIZE( environment_light, 192 );
    }
}

#endif
