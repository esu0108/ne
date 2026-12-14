#include "ne/audio/sound_stream.h"

#include <algorithm>
#include <cstring>
#include <format>

#if defined( _MSC_VER )
#pragma warning( push, 0 )
#endif
#define STB_VORBIS_HEADER_ONLY
#include <stb_vorbis.c>   // 実装は ne_stb_vorbis
#if defined( _MSC_VER )
#pragma warning( pop )
#endif

namespace ne::audio
{
    struct sound_stream::vorbis
    {
        ~vorbis()
        {
            if( decoder != nullptr )
            {
                stb_vorbis_close( decoder );
            }
        }
        stb_vorbis* decoder = nullptr;
    };

    sound_stream::sound_stream( const sound_asset& sound ) : m_sound( sound ) {}
    sound_stream::~sound_stream() = default;

    result<std::unique_ptr<sound_stream>> sound_stream::open( const sound_asset& sound, u64 start_frame )
    {
        const audio::sound* data = sound.get();
        if( data == nullptr )
        {
            return make_error( "音が読み込まれていません" );
        }
        std::unique_ptr<sound_stream> stream( new sound_stream( sound ) );
        if( data->streamed() )
        {
            stream->m_vorbis = std::make_unique<vorbis>();
            int error = 0;
            stream->m_vorbis->decoder = stb_vorbis_open_memory( reinterpret_cast<const unsigned char*>( data->encoded.data() ),
                                                                static_cast<int>( data->encoded.size() ), &error, nullptr );
            if( stream->m_vorbis->decoder == nullptr )
            {
                return make_error( std::format( "Ogg Vorbis を開けません(stb_vorbis のエラー {})", error ) );
            }
            const stb_vorbis_info info = stb_vorbis_get_info( stream->m_vorbis->decoder );
            if( static_cast<u32>( info.channels ) != data->channels || info.sample_rate != data->sample_rate )
            {
                return make_error( "Ogg Vorbis の形式が音のファイルと違います" );
            }
        }
        if( start_frame != 0 )
        {
            if( auto moved = stream->seek( start_frame ); !moved )
            {
                return moved.error();
            }
        }
        return stream;
    }

    result<void> sound_stream::seek( u64 frame )
    {
        const sound& s = source();
        m_position = std::min( frame, s.frame_count );
        if( m_vorbis )
        {
            if( m_position == 0 ? stb_vorbis_seek_start( m_vorbis->decoder ) == 0
                                : stb_vorbis_seek( m_vorbis->decoder, static_cast<unsigned int>( m_position ) ) == 0 )
            {
                return make_error( std::format( "Ogg Vorbis の {} フレームへ移れません", m_position ) );
            }
        }
        return {};
    }

    u32 sound_stream::read( std::span<i16> out, bool loop )
    {
        const sound& s = source();
        const u32 capacity = static_cast<u32>( out.size() / s.channels );
        u32 written = 0;
        while( written < capacity )
        {
            if( loop && m_position >= s.loop_end && !seek( s.loop_start ) )   // ループの頭へ(戻れなければ終わり)
            {
                break;
            }
            const u64 end = loop ? s.loop_end : s.frame_count;
            if( m_position >= end )
            {
                break;
            }
            written += read_range( out.subspan( static_cast<std::size_t>( written ) * s.channels ), end );
        }
        return written;
    }

    u32 sound_stream::read_range( std::span<i16> out, u64 end )
    {
        const sound& s = source();
        const u32 frames = static_cast<u32>( std::min<u64>( out.size() / s.channels, end - m_position ) );
        if( !m_vorbis )
        {
            std::memcpy( out.data(), s.samples.data() + m_position * s.channels, static_cast<std::size_t>( frames ) * s.channels * sizeof( i16 ) );
        }
        else
        {
            u32 done = 0;
            while( done < frames )
            {
                const int got = stb_vorbis_get_samples_short_interleaved( m_vorbis->decoder, static_cast<int>( s.channels ),
                                                                         out.data() + static_cast<std::size_t>( done ) * s.channels,
                                                                         static_cast<int>( ( frames - done ) * s.channels ) );
                if( got <= 0 )
                {
                    // デコーダーが先に終わった(エンコーダーの端の扱い): 残りは無音
                    std::fill( out.begin() + static_cast<std::ptrdiff_t>( done ) * s.channels,
                               out.begin() + static_cast<std::ptrdiff_t>( frames ) * s.channels, i16( 0 ) );
                    break;
                }
                done += static_cast<u32>( got );
            }
        }
        m_position += frames;
        return frames;
    }
}
