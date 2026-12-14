#pragma once

#include "ne/asset/texture_format.h"
#include "ne/core/guid.h"
#include "ne/core/result.h"

#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace ne::cook
{
    struct texture_build_info
    {
        u32 width = 0;
        u32 height = 0;
        u32 mip_count = 0;
        asset::texture_format::pixel_format format = asset::texture_format::pixel_format::bc7;
    };

    // RGBA8 の画像(width × height)をブロック圧縮する(bc7_srgb・bc7・bc5。端のブロックは端のピクセルを繰り返す)。
    // ブロックの行を複数のスレッドで分ける
    std::vector<std::byte> encode_blocks( std::span<const u8> rgba, u32 width, u32 height, asset::texture_format::pixel_format format );

    // 画像(PNG / JPEG など、stb_image が読めるもの)から .ntex を作る。
    //   base_color / emissive: BC7 sRGB(mip は線形の空間で縮小)
    //   normal: BC5(xy。mip は平均してから正規化し直す)
    //   orm: BC7(R = image2 の R(occlusion)、G・B = image の G・B(roughness、metallic)。無い方は 1)
    // 大きさが 4 の倍数でなければ、4 の倍数に引き伸ばす(BC の mip 0 は 4 の倍数が必要)。
    result<std::vector<std::byte>> build_texture_file( asset::texture_format::usage usage, std::span<const std::byte> image_bytes,
                                                       std::span<const std::byte> image2, const guid& id,
                                                       texture_build_info* info = nullptr );
}
