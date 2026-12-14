#pragma once

// .nsound の書き出し(PCM か、ストリーミングの音なら Ogg Vorbis)。デコードは ne/cook/sound_import.h

#include "ne/cook/sound_import.h"

#include "ne/core/guid.h"
#include "ne/core/result.h"
#include "ne/core/types.h"

#include <cstddef>
#include <optional>
#include <string>
#include <span>
#include <string_view>
#include <vector>

namespace ne::cook
{
    // .nsound のバイト列を作る。summary に「、ストリーミング(Vorbis)」「、ループ 0〜100」などを足す
    result<std::vector<std::byte>> build_sound_file( const pcm_sound& sound, const guid& id, const sound_settings& settings, std::string& summary );
}
