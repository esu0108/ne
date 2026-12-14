#pragma once

// stb_image / stb_image_write を使う関数(icon_codecs.cpp だけが stb を static で実装する。ne_cook の実装とは別の翻訳単位)

#include "ne/core/types.h"

#include <cstddef>
#include <span>
#include <vector>

namespace ne::project::detail
{
    // 幅と高さだけを読む。読めなければ false
    bool image_info( std::span<const std::byte> data, u32& width, u32& height );
    // RGBA8 に展開する。読めなければ false
    bool decode_rgba( std::span<const std::byte> data, u32& width, u32& height, std::vector<u8>& pixels );
    // RGBA8 を PNG にする
    std::vector<std::byte> encode_png( std::span<const u8> pixels, u32 width, u32 height );
}
