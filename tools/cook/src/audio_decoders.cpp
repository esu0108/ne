// 音のデコーダーの実装(dr_libs はヘッダーに実装を持つ形式。この翻訳単位だけで実装を有効にする。stb_vorbis の実装は ne_stb_vorbis)

#include "sound_builder.h"

#include <charconv>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <format>
#include <optional>
#include <string>

#define DR_WAV_IMPLEMENTATION
#define DR_FLAC_IMPLEMENTATION
#define DR_MP3_IMPLEMENTATION
#define DR_WAV_NO_STDIO
#define DR_FLAC_NO_STDIO
#define DR_MP3_NO_STDIO
#include <dr_flac.h>
#include <dr_mp3.h>
#include <dr_wav.h>

#define STB_VORBIS_HEADER_ONLY
#include <stb_vorbis.c>

namespace ne::cook
{
    namespace
    {
        // ライブラリが malloc で返したサンプルを受け取る
        result<pcm_sound> take( i16* samples, u64 frames, u32 channels, u32 sample_rate, void ( *release )( void* ) )
        {
            if( samples == nullptr )
            {
                return make_error( "音をデコードできません" );
            }
            pcm_sound sound;
            sound.sample_rate = sample_rate;
            sound.channels = channels;
            sound.samples.assign( samples, samples + frames * channels );
            release( samples );
            return sound;
        }

        void free_dr_wav( void* p ) { drwav_free( p, nullptr ); }
        void free_dr_flac( void* p ) { drflac_free( p, nullptr ); }
        void free_dr_mp3( void* p ) { drmp3_free( p, nullptr ); }
        void free_c( void* p ) { std::free( p ); }

        // OGG のコメントのループの位置(LOOPSTART と LOOPLENGTH。フレーム。RPG ツクールなどが使う書き方)
        void read_loop_tags( std::span<const std::byte> data, pcm_sound& sound )
        {
            int error = 0;
            stb_vorbis* vorbis = stb_vorbis_open_memory( reinterpret_cast<const unsigned char*>( data.data() ), static_cast<int>( data.size() ), &error,
                                                         nullptr );
            if( vorbis == nullptr )
            {
                return;
            }
            const stb_vorbis_comment comments = stb_vorbis_get_comment( vorbis );
            const auto number = []( std::string_view text ) -> std::optional<u64> {
                u64 value = 0;
                const auto [ end, ec ] = std::from_chars( text.data(), text.data() + text.size(), value );
                return ec == std::errc() && end == text.data() + text.size() ? std::optional<u64>( value ) : std::nullopt;
            };
            for( int i = 0; i < comments.comment_list_length; ++i )
            {
                const std::string_view entry( comments.comment_list[ i ] );
                const std::size_t equal = entry.find( '=' );
                if( equal == std::string_view::npos )
                {
                    continue;
                }
                std::string key( entry.substr( 0, equal ) );
                std::ranges::transform( key, key.begin(), []( char c ) { return static_cast<char>( c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c ); } );
                if( key == "LOOPSTART" )
                {
                    sound.loop_start = number( entry.substr( equal + 1 ) );
                }
                else if( key == "LOOPLENGTH" )
                {
                    sound.loop_length = number( entry.substr( equal + 1 ) );
                }
            }
            stb_vorbis_close( vorbis );
        }

        // 3 チャンネル以上は、偶数番目を左、奇数番目を右として平均する(5.1 などの厳密な混ぜ方ではない)
        void mix_down_to_stereo( pcm_sound& sound )
        {
            if( sound.channels <= 2 )
            {
                return;
            }
            const u64 frames = sound.frame_count();
            std::vector<i16> stereo( frames * 2 );
            for( u64 f = 0; f < frames; ++f )
            {
                i32 sums[ 2 ] = {};
                u32 counts[ 2 ] = {};
                for( u32 c = 0; c < sound.channels; ++c )
                {
                    sums[ c & 1 ] += sound.samples[ f * sound.channels + c ];
                    ++counts[ c & 1 ];
                }
                stereo[ f * 2 ] = static_cast<i16>( sums[ 0 ] / static_cast<i32>( counts[ 0 ] ) );
                stereo[ f * 2 + 1 ] = static_cast<i16>( sums[ 1 ] / static_cast<i32>( counts[ 1 ] ) );
            }
            sound.samples = std::move( stereo );
            sound.channels = 2;
        }
    }

    result<pcm_sound> decode_sound( std::span<const std::byte> data, std::string_view extension )
    {
        result<pcm_sound> decoded = make_error( std::format( "音の形式に対応していません: {}", extension ) );
        if( extension == ".wav" )
        {
            unsigned int channels = 0;
            unsigned int rate = 0;
            drwav_uint64 frames = 0;
            i16* samples = drwav_open_memory_and_read_pcm_frames_s16( data.data(), data.size(), &channels, &rate, &frames, nullptr );
            decoded = take( samples, frames, channels, rate, &free_dr_wav );
        }
        else if( extension == ".flac" )
        {
            unsigned int channels = 0;
            unsigned int rate = 0;
            drflac_uint64 frames = 0;
            i16* samples = drflac_open_memory_and_read_pcm_frames_s16( data.data(), data.size(), &channels, &rate, &frames, nullptr );
            decoded = take( samples, frames, channels, rate, &free_dr_flac );
        }
        else if( extension == ".mp3" )
        {
            drmp3_config config = {};
            drmp3_uint64 frames = 0;
            i16* samples = drmp3_open_memory_and_read_pcm_frames_s16( data.data(), data.size(), &config, &frames, nullptr );
            decoded = take( samples, frames, config.channels, config.sampleRate, &free_dr_mp3 );
        }
        else if( extension == ".ogg" )
        {
            int channels = 0;
            int rate = 0;
            short* samples = nullptr;
            const int frames = stb_vorbis_decode_memory( reinterpret_cast<const unsigned char*>( data.data() ), static_cast<int>( data.size() ),
                                                         &channels, &rate, &samples );
            decoded = frames < 0 ? result<pcm_sound>( make_error( "OGG Vorbis をデコードできません" ) )
                                 : take( samples, static_cast<u64>( frames ), static_cast<u32>( channels ), static_cast<u32>( rate ), &free_c );
            if( decoded )
            {
                read_loop_tags( data, decoded.value() );
            }
        }
        if( !decoded )
        {
            return decoded;
        }
        if( decoded->channels == 0 || decoded->sample_rate == 0 || decoded->samples.empty() )
        {
            return make_error( "音が空です" );
        }
        mix_down_to_stereo( decoded.value() );
        return decoded;
    }

    sound_loop resolve_loop( const pcm_sound& sound, std::optional<u64> loop_start, std::optional<u64> loop_end ) noexcept
    {
        sound_loop loop{ .start = loop_start.value_or( sound.loop_start.value_or( 0 ) ), .end = sound.frame_count() };
        if( loop_end && *loop_end != 0 )
        {
            loop.end = *loop_end;
        }
        else if( !loop_start && sound.loop_start && sound.loop_length )
        {
            loop.end = *sound.loop_start + *sound.loop_length;
        }
        return loop;
    }

    bool is_sound_extension( std::string_view extension ) noexcept
    {
        return extension == ".wav" || extension == ".flac" || extension == ".mp3" || extension == ".ogg";
    }
}
