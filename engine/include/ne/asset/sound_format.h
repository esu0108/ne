#pragma once

// 変換済みの音のファイル(.nsound)の形式。ne_cook が書き出し、エンジンが読み込む(chunk_file.h の形)。
//
// チャンク:
//   INFO  sound_info(形式・サンプリングレート・チャンネル数・長さ・ループの範囲)
//   DATA  pcm_s16 … チャンネルを交互に並べた 16bit 符号付き整数(frame_count × channels 個)
//         vorbis  … Ogg Vorbis のストリーム(実行時に少しずつデコードする。ストリーミングの音)
//
// 元のサンプリングレートとチャンネル数(1 か 2)をそのまま持つ。出力のデバイスのレートへの変換は再生側(XAudio2)が行う。
// ループの範囲はフレームで [loop_start, loop_end)。ループする音は、最初から loop_end まで鳴った後、loop_start へ戻る
// (イントロを付けて途中から繰り返せる)。リトルエンディアン。

#include "ne/asset/chunk_file.h"
#include "ne/core/types.h"

namespace ne::asset::sound_format
{
    inline constexpr u32 magic = chunk_file::make_fourcc( 'N', 'E', 'S', 'D' );
    inline constexpr u32 version = 1;
    inline constexpr u32 max_channels = 2;

    inline constexpr u32 chunk_info = chunk_file::make_fourcc( 'I', 'N', 'F', 'O' );
    inline constexpr u32 chunk_data = chunk_file::make_fourcc( 'D', 'A', 'T', 'A' );

    enum class codec : u32
    {
        pcm_s16 = 1,
        vorbis = 2,
    };

    struct sound_info
    {
        codec format;
        u32 sample_rate;   // サンプリングレート(Hz)
        u32 channels;      // チャンネルの数(1 か 2)
        u32 reserved;
        u64 frame_count;   // フレームの数(1 チャンネルあたりのサンプルの数)
        u64 loop_start;    // ループの始まり(フレーム)
        u64 loop_end;      // フレーム(loop_start < loop_end <= frame_count)
    };
    static_assert( sizeof( sound_info ) == 40 );
}
