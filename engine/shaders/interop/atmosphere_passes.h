// atmosphere.hlsl と ne.atmosphere(features/atmosphere.cpp)が共有する定義。式と表の形は ne/interop/atmosphere.h
#ifndef NE_INTEROP_ATMOSPHERE_PASSES_H
#define NE_INTEROP_ATMOSPHERE_PASSES_H

#include "ne/interop/atmosphere.h"

namespace ne
{
    namespace shader
    {
        static const uint atmosphere_group_size = 8;   // 8x8

        // ルート定数(b0)。パスが使うものだけを入れる(ほかは invalid_index)
        struct atmosphere_constants
        {
            uint transmittance;         // 透過率の表
            uint multiple_scattering;   // 多重散乱の表
            uint sky_view;              // 空の見え方の表
            uint aerial;                // 空気遠近の表
            uint color;                 // scene_color(描く)
            uint depth;                 // scene_depth(描く)
            uint width;                 // 書く先の大きさ
            uint height;
        };
        NE_SHADER_SIZE( atmosphere_constants, 32 );

        // フレームの定数(b1)。描くときのカメラの値はビューの定数(b2。ne/interop/view.h)
        struct atmosphere_frame
        {
            atmosphere::parameters sky;         // 大気
            float3   camera_atmosphere;         // カメラの大気の座標(km。render::atmosphere_position())
            float    sun_disk_scale;            // 円盤の輝度 = 照度 × これ(円盤の立体角の逆数)
            float3   sun_direction;             // 太陽への向き(単位。大気の座標の軸はワールドと同じ)
            float    lut_view_height;           // 空の見え方・空気遠近の表を作った高さ(km。惑星の中心から)
            float3   sun_illuminance;           // 大気の外の照度
            float    lut_sun_zenith_cos;        // そのときの太陽の天頂角の cos
            float    aerial_distance;           // 空気遠近の表の一番奥(km)
            uint     aerial_enabled;            // 0 なら空気遠近を掛けない
            float    sun_cos_radius;            // 太陽の円盤: 視線と太陽の cos がこれより大きい所(2 より大きければ描かない)
            float    padding;
        };
        NE_SHADER_SIZE( atmosphere_frame, 160 );
    }
}

#endif
