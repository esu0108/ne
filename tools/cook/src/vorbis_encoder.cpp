#include "vorbis_encoder.h"

#include <vorbis/vorbisenc.h>

#include <algorithm>
#include <cstring>
#include <format>

namespace ne::cook
{
    namespace
    {
        // libvorbis の状態(作った順の逆に片付ける)
        class vorbis_state final : non_copyable
        {
        public:
            vorbis_state() { vorbis_info_init( &info ); }
            ~vorbis_state()
            {
                if( stream_ready )
                {
                    ogg_stream_clear( &stream );
                }
                if( block_ready )
                {
                    vorbis_block_clear( &block );
                }
                if( dsp_ready )
                {
                    vorbis_dsp_clear( &dsp );
                }
                vorbis_comment_clear( &comment );
                vorbis_info_clear( &info );
            }

            vorbis_info info{};
            vorbis_comment comment{};
            vorbis_dsp_state dsp{};
            vorbis_block block{};
            ogg_stream_state stream{};
            bool dsp_ready = false;
            bool block_ready = false;
            bool stream_ready = false;
        };

        void append( std::vector<std::byte>& out, const ogg_page& page )
        {
            const auto add = [ & ]( const unsigned char* data, long size ) {
                const auto* bytes = reinterpret_cast<const std::byte*>( data );
                out.insert( out.end(), bytes, bytes + size );
            };
            add( page.header, page.header_len );
            add( page.body, page.body_len );
        }
    }

    result<std::vector<std::byte>> encode_vorbis( const pcm_sound& sound, float quality )
    {
        vorbis_state s;
        vorbis_comment_init( &s.comment );
        if( vorbis_encode_init_vbr( &s.info, static_cast<long>( sound.channels ), static_cast<long>( sound.sample_rate ),
                                    std::clamp( quality, -0.1f, 1.0f ) ) != 0 )
        {
            return make_error( std::format( "Ogg Vorbis のエンコーダーを作れません({} Hz、{} ch)", sound.sample_rate, sound.channels ) );
        }
        vorbis_comment_add_tag( &s.comment, "ENCODER", "ne_cook" );
        s.dsp_ready = vorbis_analysis_init( &s.dsp, &s.info ) == 0;
        s.block_ready = s.dsp_ready && vorbis_block_init( &s.dsp, &s.block ) == 0;
        s.stream_ready = s.block_ready && ogg_stream_init( &s.stream, 1 ) == 0;   // シリアル番号は 1 つのストリームなので何でもよい
        if( !s.stream_ready )
        {
            return make_error( "Ogg Vorbis のエンコーダーを作れません" );
        }

        std::vector<std::byte> out;
        ogg_page page{};
        {
            ogg_packet header{}, comments{}, codebooks{};
            vorbis_analysis_headerout( &s.dsp, &s.comment, &header, &comments, &codebooks );
            ogg_stream_packetin( &s.stream, &header );
            ogg_stream_packetin( &s.stream, &comments );
            ogg_stream_packetin( &s.stream, &codebooks );
            while( ogg_stream_flush( &s.stream, &page ) != 0 )   // 音のデータは新しいページから
            {
                append( out, page );
            }
        }

        constexpr u64 block_frames = 4096;
        const u64 frames = sound.frame_count();
        const u32 channels = sound.channels;
        u64 done = 0;
        bool ended = false;
        bool finished = false;
        while( !finished )
        {
            const u64 count = std::min( block_frames, frames - done );
            if( count == 0 )
            {
                if( ended )
                {
                    return make_error( "Ogg Vorbis のエンコードが終わりません" );
                }
                vorbis_analysis_wrote( &s.dsp, 0 );   // 終わり(残りを出し切る)
                ended = true;
            }
            else
            {
                float** buffer = vorbis_analysis_buffer( &s.dsp, static_cast<int>( count ) );
                for( u64 f = 0; f < count; ++f )
                {
                    for( u32 c = 0; c < channels; ++c )
                    {
                        buffer[ c ][ f ] = static_cast<float>( sound.samples[ ( done + f ) * channels + c ] ) / 32768.0f;
                    }
                }
                vorbis_analysis_wrote( &s.dsp, static_cast<int>( count ) );
                done += count;
            }
            while( vorbis_analysis_blockout( &s.dsp, &s.block ) == 1 )
            {
                vorbis_analysis( &s.block, nullptr );
                vorbis_bitrate_addblock( &s.block );
                ogg_packet packet{};
                while( vorbis_bitrate_flushpacket( &s.dsp, &packet ) != 0 )
                {
                    ogg_stream_packetin( &s.stream, &packet );
                    while( ogg_stream_pageout( &s.stream, &page ) != 0 )
                    {
                        append( out, page );
                        finished = ogg_page_eos( &page ) != 0;
                    }
                }
            }
        }
        return out;
    }
}
