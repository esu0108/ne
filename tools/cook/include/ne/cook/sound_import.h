#pragma once

// 音の元ファイル(WAV / FLAC / MP3 / OGG Vorbis)のデコードと、メタファイルの変換の設定。ne_cook が .nsound を作るのと、
// エディタの音のタブ(波形・試聴・設定)が使う

#include "ne/asset/meta_file.h"
#include "ne/core/result.h"
#include "ne/core/types.h"

#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace ne::cook
{
    // デコードした音(チャンネルを交互に並べた 16bit の PCM)
    struct pcm_sound
    {
        u32 sample_rate = 0;
        u32 channels = 0;
        std::vector<i16> samples;
        std::optional<u64> loop_start;    // 元のファイルにあったループの位置(OGG の LOOPSTART / LOOPLENGTH。フレーム)
        std::optional<u64> loop_length;

        u64 frame_count() const noexcept { return channels != 0 ? samples.size() / channels : 0; }
    };

    // ファイルの中身をデコードする。extension は小文字で "." 付き(".wav" など)。3 チャンネル以上はステレオに混ぜる
    result<pcm_sound> decode_sound( std::span<const std::byte> data, std::string_view extension );

    // メタファイルの音の変換の設定
    //   stream = true        Ogg Vorbis で入れ、実行時に少しずつデコードする(BGM など長い音)
    //   quality = 0.4        Vorbis の品質(-0.1〜1.0)
    //   loop_start = 22050   ループの範囲(フレーム)。無いか空なら自動(resolve_loop())
    //   loop_end = 66150
    struct sound_settings
    {
        bool stream = false;
        float quality = 0.4f;
        std::optional<u64> loop_start;
        std::optional<u64> loop_end;

        friend bool operator==( const sound_settings&, const sound_settings& ) = default;
    };

    // メタファイルの音の設定を読む(品質が範囲の外・フレームの数でない値はエラー)
    result<sound_settings> read_sound_settings( const asset::meta_file& meta );
    // 書く(ほかのキーは残す。自動は、書いてあれば空の値にする)
    void write_sound_settings( asset::meta_file& meta, const sound_settings& settings );

    // ループの範囲 [start, end)(フレーム)
    struct sound_loop
    {
        u64 start = 0;
        u64 end = 0;
        friend bool operator==( const sound_loop&, const sound_loop& ) = default;
    };

    // 設定(メタファイルの loop_start / loop_end。無いか loop_end が 0 なら自動)から決めるループの範囲。自動は元のファイルの
    // LOOPSTART / LOOPLENGTH(loop_start を書いたときは end に使わない)、それも無ければ 0 と最後。範囲は検証しない
    sound_loop resolve_loop( const pcm_sound& sound, std::optional<u64> loop_start, std::optional<u64> loop_end ) noexcept;

    // 変換できる音の拡張子(小文字で "." 付き)
    bool is_sound_extension( std::string_view extension ) noexcept;
}
