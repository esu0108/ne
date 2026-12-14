// gtao.hlsl と ne.gtao(features/gtao.cpp)が共有する定義
#ifndef NE_INTEROP_GTAO_H
#define NE_INTEROP_GTAO_H

#include "ne/interop/types.h"

namespace ne
{
    namespace shader
    {
        static const uint gtao_group_size = 8;        // 8x8 スレッド。main と denoise は1スレッドが1ピクセル
        static const uint gtao_prefilter_tile = 16;   // prefilter は1グループが mip 0 の 16x16 を受け持つ(1スレッドが 2x2)
        static const uint gtao_depth_mip_count = 5;   // ビュー空間の距離の mip の数(prefilter が1回で作る)

        // ルート定数(b0)。使わない値は invalid_index か 0
        struct gtao_constants
        {
            uint depth;        // prefilter: scene_depth / main: ビュー空間の距離の mip
            uint gbuffer_b;    // main
            uint ao_in;        // denoise
            uint edges;        // denoise
            uint width;        // このディスパッチの対象の大きさ(prefilter は scene_depth の大きさ)
            uint height;
            uint base_mip;     // main: AO の解像度に対応する距離の mip(フル解像度で 0、半分で 1)
            uint final_pass;   // denoise: 最後の回なら 1
        };
        NE_SHADER_SIZE( gtao_constants, 32 );

        // フレームの定数(b1)。ビュー行列と近い面はビューの定数(b2。ne/interop/view.h)
        struct gtao_frame
        {
            float2   ndc_to_view_mul;                // uv(0〜1、y 下向き)→ ビュー空間の xy / z
            float2   ndc_to_view_add;
            float2   ndc_to_view_mul_x_pixel_size;   // AO の解像度の1ピクセル分
            float2   viewport_pixel_size;            // AO の解像度の 1 / 大きさ
            float    effect_radius;                  // ワールドの長さ(メートル)
            float    effect_falloff_range;
            float    radius_multiplier;
            float    final_value_power;
            float    depth_mip_sampling_offset;
            float    sample_distribution_power;
            float    thin_occluder_compensation;
            float    denoise_blur_beta;
            uint     slice_count;
            uint     steps_per_slice;
            uint     noise_index;   // ノイズの位相(時間方向に積み上げるときはフレームごとに変える。0〜63)
        };
        NE_SHADER_SIZE( gtao_frame, 76 );
    }
}

#endif
