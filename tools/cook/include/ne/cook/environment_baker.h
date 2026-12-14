#pragma once

// 環境マップのベイク: HDR のパノラマ(正距円筒)から、GGX でプリフィルタしたキューブマップ(BC6H)と照度の SH を作る。
// cook は環境(.hdr / .exr)をこれで変換する(cook_options::environment)。重いので実装は GPU(gpu_environment_baker.h)。
//
// 向きは ne の向き(右手系・Y が上・-Z が前)。パノラマの中央が -Z、右へ行くと +X、上端が +Y
// (u = 0.5 + atan2( x, -z ) ÷ 2π、v = acos( y ) ÷ π)。出力の並びと向きは ne/asset/environment_format.h

#include "ne/core/result.h"
#include "ne/core/types.h"

#include <array>
#include <cstddef>
#include <vector>

namespace ne::cook
{
    // 線形 RGB の HDR 画像(行は上から。width × height × 3 の float)
    struct panorama_image
    {
        u32 width = 0;
        u32 height = 0;
        std::vector<float> rgb;
    };

    struct environment_bake_settings
    {
        u32 face_size = 256;       // キューブマップの面の一辺(2 の累乗、16〜2048)。mip は 4 × 4 まで
        u32 sample_count = 256;    // プリフィルタで 1 画素あたりに取るサンプルの数
        bool high_quality = true;  // BC6H で 2 つの区画のモードも試す(遅いが品質が良い)
    };

    struct baked_environment
    {
        u32 face_size = 0;
        u32 mip_count = 0;
        std::vector<std::byte> cube;                       // BC6H。面ごとに mip 0 から(environment_format の ECUB の並び)
        std::array<std::array<float, 3>, 9> sh = {};       // 照度 ÷ π の SH(rgb。基底は ne/interop/sh.h)
    };

    // 面の一辺から mip の数を求める(4 × 4 まで)
    constexpr u32 environment_mip_count( u32 face_size ) noexcept
    {
        u32 count = 0;
        for( u32 size = face_size; size >= 4; size /= 2 )
        {
            ++count;
        }
        return count;
    }

    class environment_baker
    {
    public:
        virtual ~environment_baker() = default;

        virtual result<baked_environment> bake( const panorama_image& panorama, const environment_bake_settings& settings ) = 0;

        // ベイクの中身のバージョン(シェーダーが変われば変わる。変換のキャッシュキーに混ぜる。読めなければ 0)
        virtual u64 version() = 0;

        // split-sum の BRDF の表(ne/asset/brdf_lut_format.h の大きさと見本の数。R16G16_FLOAT を行ごとに詰めたもの)
        virtual result<std::vector<std::byte>> bake_brdf_lut() = 0;
    };
}
