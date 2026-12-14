#pragma once

// 音のアセット(.nsound を読み込んだもの)と、そのストレージ。
//
// - PCM の音(効果音など): サンプルをメモリに置いたまま再生する(XAudio2 がそのまま読む)
// - ストリーミングの音(BGM など。cook のメタファイルの stream=true): Ogg Vorbis のままメモリに置き、鳴らしながら少しずつ
//   デコードする(audio/sound_stream.h)。3 分のステレオで約 3 MB
// 再生中のボイスは sound_asset の参照を持つので、鳴っている間はデータが解放されない。
// ループする音は、最初から loop_end まで鳴った後、loop_start へ戻る(イントロを付けて途中から繰り返せる)。

#include "ne/asset/asset.h"
#include "ne/asset/file_assets.h"
#include "ne/asset/sound_format.h"
#include "ne/core/result.h"
#include "ne/core/types.h"

#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

namespace ne::audio
{
    // samples と encoded は file の中を指すので、移すだけ(コピーすると元の file を指したままになる)
    struct sound
    {
        sound() = default;
        sound( sound&& ) noexcept = default;
        sound& operator=( sound&& ) noexcept = default;
        sound( const sound& ) = delete;
        sound& operator=( const sound& ) = delete;

        guid id;
        asset::sound_format::codec format = asset::sound_format::codec::pcm_s16;
        u32 sample_rate = 0;
        u32 channels = 0;                 // チャンネルの数(1 か 2)
        u64 frame_count = 0;
        u64 loop_start = 0;               // ループの始まり(フレーム)
        u64 loop_end = 0;                 // フレーム(loop_start < loop_end <= frame_count)
        std::vector<std::byte> file;      // ファイルの中身(samples と encoded はこの中を指す)
        std::span<const i16> samples;     // PCM のとき: サンプル(チャンネルを交互に並べた 16bit)
        std::span<const std::byte> encoded;   // ストリーミングのとき: Ogg Vorbis のデータ

        bool streamed() const noexcept { return format == asset::sound_format::codec::vorbis; }
        double duration() const noexcept { return sample_rate != 0 ? static_cast<double>( frame_count ) / sample_rate : 0.0; }

        // 一覧(asset_manifest.txt)でのアセットの種類の名前(asset::file_assets が種類の確認に使う)
        static constexpr std::string_view asset_type = "sound";
        static constexpr std::string_view label = "音";
        static result<sound> load( std::vector<std::byte> file_bytes, const guid& asset_id );
    };

    using sound_asset = asset::asset<sound>;

    // 音のアセットのストレージ(非同期の読み込み。asset/file_assets.h)。
    // 再生中のボイスが参照を持つので、audio_device より後に破棄する
    using sound_assets = asset::file_assets<sound>;

    // メモリの PCM(チャンネルを交互に並べた 16bit)から音を作る(エディタの試聴。loop_end が 0 なら最後まで。範囲は収める)。
    // アセットにするには asset::memory_assets<sound>
    sound make_pcm_sound( u32 sample_rate, u32 channels, std::span<const i16> samples, u64 loop_start = 0, u64 loop_end = 0 );

    // 再生の位置: start から advanced フレーム進んだ所(loop なら loop_end で loop_start に戻る。ループしなければ frame_count で止まる)
    u64 advance_position( const sound& s, u64 start, u64 advanced, bool loop ) noexcept;
}
