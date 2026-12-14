#pragma once

// CPU で環境光(プリフィルタしたキューブマップとディフューズの SH)を作る。実行中に作る環境(ne.atmosphere の空)に使う。
// アセットの環境(.nibl)は ne_cook が GPU で作る。作り方と向きの決まりは同じで、向きの割り付け(パノラマ・キューブマップ)と
// 見本の選び方は共有の ne/interop/sampling.h:
//   mip 0 はぼかさず、mip m は roughness m ÷ ( mip_count − 1 ) の GGX(N = V = R)で重要度サンプリングする。
//   見本はパノラマの mip を確率密度から選ぶ(filtered importance sampling)
//   SH は照度 ÷ π(基底は ne/interop/sh.h)

#include "ne/core/types.h"
#include "ne/interop/sh.h"

#include <glm/glm.hpp>

#include <array>
#include <vector>

namespace ne::render
{
    // 放射輝度のパノラマ(行の順。上の行が真上。割り付けは shader::sampling::panorama_uv())
    struct environment_panorama
    {
        u32 width = 0;
        u32 height = 0;
        std::vector<glm::vec3> radiance;
    };

    struct environment_bake_settings
    {
        u32 face_size = 32;      // キューブマップの面の一辺(ピクセル。mip は 1 × 1 まで作る)
        u32 sample_count = 64;   // mip 1 から先の、画素ごとの GGX の見本の数
    };

    // 作った環境
    struct baked_environment
    {
        u32 face_size = 0;
        u32 mip_count = 0;
        std::vector<u16> texels;   // RGBA の半精度。面(+X、−X、+Y、−Y、+Z、−Z)ごとに mip 0 から、各 mip は行の順
        std::array<glm::vec3, shader::sh9_count> irradiance_sh = {};   // 照度 ÷ π の SH(基底は ne/interop/sh.h)
    };

    // face の mip の画素の位置(texels の添字。RGBA の 4 つで 1 画素)
    std::size_t baked_texel_offset( const baked_environment& environment, u32 face, u32 mip ) noexcept;

    baked_environment bake_environment( const environment_panorama& panorama, const environment_bake_settings& settings = {} );
}
