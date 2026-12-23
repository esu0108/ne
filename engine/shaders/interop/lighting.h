// lighting.hlsl と ne.lighting(features/lighting.cpp)が共有する定義
#ifndef NE_INTEROP_LIGHTING_H
#define NE_INTEROP_LIGHTING_H

#include "ne/interop/environment.h"
#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        static const uint lighting_group_size = 8;   // 8x8 ピクセル

        // ルート定数(b0)
        struct lighting_constants
        {
            uint gbuffer_a;
            uint gbuffer_b;
            uint gbuffer_c;
            uint gbuffer_d;
            uint depth;
            uint ambient_occlusion;
            uint color_in;
            uint width;
            uint height;
            uint shadow_cascades;   // invalid_index なら影なし
            uint shadow_map;
            uint light_clusters;    // スロット light_clusters。invalid_index なら点光源・スポットライトなし
            uint local_shadows;     // スロット local_shadows。invalid_index なら点光源・スポットライトの影なし
            uint local_shadow_atlas;
            uint ddgi;                // スロット ddgi。invalid_index なら DDGI なし
            uint ddgi_index;          // スロット ddgi_index
        };
        NE_SHADER_SIZE( lighting_constants, 64 );   // ルート定数の上限(16 個)いっぱい

        // フレームの定数(b1)。カメラの値はビューの定数(b2。ne/interop/view.h)
        struct lighting_frame
        {
            float3   light_direction;     // 光が進む向き(正規化済み)
            uint     specular_reflection;   // スロット specular_reflection(ne.reflections)。invalid_index ならスペキュラは環境のまま
            float3   light_illuminance;   // 照度(線形 RGB)
            uint     irradiance_volumes;  // スロット irradiance_volumes(ne.irradiance_volume)。invalid_index なら照度のボリュームなし
            environment_light environment;   // 環境光
        };
        NE_SHADER_SIZE( lighting_frame, 224 );
    }
}

#endif
