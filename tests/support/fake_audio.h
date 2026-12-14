#pragma once

// 偽の audio_device(XAudio2 の代わり)。音は鳴らさず、ボイスの状態だけを持つ。
// ボイスは play() で鳴り始め、finish_voice() で「最後まで鳴った」ことにできる(次の update() で片付く)。
// advance_voice() で再生の位置を進める(position() が返す。ループは loop_start に戻る)。
// fail_audio_device_create( true ) の間は audio_device::create() が失敗する(出力のデバイスの無い PC。create_or_null() は null のデバイスになる)。
// 下の関数は偽物のデバイスだけに使う(null のデバイスを渡すとアサート)。

#include "ne/audio/audio_device.h"

#include <optional>
#include <vector>

namespace ne::test
{
    struct fake_voice
    {
        audio::voice_id id;
        guid sound;
        float volume = 0.0f;
        float pitch = 0.0f;
        bool loop = false;
        std::optional<float> pan;
        u64 start_frame = 0;
        audio::audio_bus bus = audio::audio_bus::sfx;
        bool paused = false;
        bool playing = false;   // false: 止めた / 鳴り終わった(次の update() で片付く)
    };

    // 片付いていないボイス
    std::vector<fake_voice> fake_voices( const audio::audio_device& device );
    void finish_voice( audio::audio_device& device, audio::voice_id voice );
    void advance_voice( audio::audio_device& device, audio::voice_id voice, u64 frames );
    u32 fake_update_count( const audio::audio_device& device );
    void fail_audio_device_create( bool fail );
}
