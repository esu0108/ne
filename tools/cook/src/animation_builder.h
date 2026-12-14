#pragma once

#include "model_data.h"

#include "ne/core/guid.h"

#include <cstddef>
#include <vector>

namespace ne::cook
{
    // スケルトンの .nskel の中身
    std::vector<std::byte> build_skeleton_file( const skeleton_data& skeleton, const guid& id );

    // クリップの .nanim の中身。値が変わらないトラックは定数にする
    std::vector<std::byte> build_animation_file( const animation_data& animation, const guid& id, const guid& skeleton );
}
