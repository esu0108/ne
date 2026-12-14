#pragma once

// 音を少しずつ PCM にする(ストリーミングの音は Ogg Vorbis をデコードし、PCM の音はそのままコピーする)。
// 音のデバイスが、鳴らしながら次のバッファを作るのに使う。1 つのスレッドから使う(デバイスのデコードのスレッドなど)。
//
//   auto stream = audio::sound_stream::open( sound );
//   const u32 frames = ( *stream )->read( buffer, true );   // ループ: loop_end まで来たら loop_start から続ける

#include "ne/audio/sound.h"
#include "ne/core/result.h"
#include "ne/core/types.h"

#include <memory>
#include <span>

namespace ne::audio
{
    class sound_stream final : non_copyable
    {
    public:
        // sound は ready のもの。参照を持つので、ストリームがある間はデータが解放されない
        static result<std::unique_ptr<sound_stream>> open( const sound_asset& sound, u64 start_frame = 0 );
        ~sound_stream();

        // out(チャンネルを交互に並べる)に、入るだけのフレームを書いて、書いたフレームの数を返す(0 なら終わり)。
        // loop なら loop_end で loop_start に戻って続ける(つなぎ目は途切れない)。ループしなければ frame_count で終わる
        u32 read( std::span<i16> out, bool loop );

        // 次に読むフレームを変える(frame_count より後なら終わり)
        result<void> seek( u64 frame );
        u64 position() const noexcept { return m_position; }
        const sound& source() const noexcept { return *m_sound.get(); }

    private:
        explicit sound_stream( const sound_asset& sound );
        u32 read_range( std::span<i16> out, u64 end );   // position から end の手前まで

        struct vorbis;
        sound_asset m_sound;
        std::unique_ptr<vorbis> m_vorbis;   // ストリーミングの音だけ
        u64 m_position = 0;
    };
}
