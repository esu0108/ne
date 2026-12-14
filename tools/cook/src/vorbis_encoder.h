#pragma once

// Ogg Vorbis のエンコード(libvorbis)。ストリーミングの音を .nsound に入れるときに使う

#include "sound_builder.h"

#include "ne/core/result.h"

#include <cstddef>
#include <vector>

namespace ne::cook
{
    // quality は libvorbis の VBR の品質(-0.1〜1.0。0.4 でステレオ約 128 kbps)
    result<std::vector<std::byte>> encode_vorbis( const pcm_sound& sound, float quality );
}
