#pragma once

// Radiance HDR(.hdr。RGBE)を書く。環境マップの撮影(エディタ)が使う。読むのは ne_cook(panorama_reader)。
// 幅が 8〜32767 なら行ごとに新しい RLE の形(そのまま並べる塊だけ)、それ以外は画素をそのまま並べる。負・NaN・無限大は 0

#include "ne/core/types.h"

#include <glm/glm.hpp>

#include <cstddef>
#include <span>
#include <vector>

namespace ne::asset
{
    // width × height の線形の値(行の順。上の行から)のファイルの中身
    std::vector<std::byte> write_radiance_hdr( u32 width, u32 height, std::span<const glm::vec3> radiance );
}
