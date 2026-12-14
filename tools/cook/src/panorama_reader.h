#pragma once

// HDR のパノラマ(正距円筒)の読み込み: Radiance HDR(.hdr。stb_image)と OpenEXR(.exr。tinyexr)

#include "ne/cook/environment_baker.h"

#include <cstddef>
#include <span>
#include <string_view>

namespace ne::cook
{
    // ext の形式として読む(アルファは捨てる)
    result<panorama_image> read_panorama( std::span<const std::byte> bytes, std::string_view ext );
}
