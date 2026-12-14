#include "sound_builder.h"

#include "vorbis_encoder.h"

#include "ne/asset/chunk_file.h"
#include "ne/asset/sound_format.h"

#include <charconv>
#include <format>

namespace ne::cook
{
    namespace
    {
        // メタファイルのフレームの数(無い・空ならなし)
        result<std::optional<u64>> frame_setting( const asset::meta_file& meta, std::string_view key )
        {
            const std::string_view text = meta.get( key );
            if( text.empty() )
            {
                return std::optional<u64>();
            }
            u64 value = 0;
            const auto [ end, ec ] = std::from_chars( text.data(), text.data() + text.size(), value );
            if( ec != std::errc() || end != text.data() + text.size() )
            {
                return make_error( std::format( "{} はフレームの数(0 以上の整数)にしてください: {}", key, text ) );
            }
            return std::optional<u64>( value );
        }

        std::string frames_text( std::optional<u64> frames ) { return frames ? std::to_string( *frames ) : std::string(); }
    }

    result<sound_settings> read_sound_settings( const asset::meta_file& meta )
    {
        sound_settings settings{ .stream = meta.get_bool( "stream", false ), .quality = meta.get_float( "quality", 0.4f ) };
        if( settings.quality < -0.1f || settings.quality > 1.0f )
        {
            return make_error( "quality は -0.1〜1.0 にしてください" );
        }
        auto loop_start = frame_setting( meta, "loop_start" );
        if( !loop_start )
        {
            return loop_start.error();
        }
        auto loop_end = frame_setting( meta, "loop_end" );
        if( !loop_end )
        {
            return loop_end.error();
        }
        settings.loop_start = *loop_start;
        settings.loop_end = *loop_end;
        return settings;
    }

    void write_sound_settings( asset::meta_file& meta, const sound_settings& settings )
    {
        meta.set( "stream", settings.stream ? "true" : "false" );
        meta.set( "quality", std::format( "{}", settings.quality ) );
        for( const auto& [ key, value ] : { std::pair{ "loop_start", settings.loop_start }, std::pair{ "loop_end", settings.loop_end } } )
        {
            if( value || !meta.get( key ).empty() )
            {
                meta.set( key, frames_text( value ) );
            }
        }
    }

    result<std::vector<std::byte>> build_sound_file( const pcm_sound& sound, const guid& id, const sound_settings& settings, std::string& summary )
    {
        namespace sf = asset::sound_format;
        const u64 frames = sound.frame_count();
        const auto [ loop_start, loop_end ] = resolve_loop( sound, settings.loop_start, settings.loop_end );
        if( loop_start >= loop_end || loop_end > frames )
        {
            return make_error( std::format( "ループの範囲が正しくありません(loop_start {}、loop_end {}、長さ {} フレーム)", loop_start, loop_end, frames ) );
        }

        const sf::sound_info info{ .format = settings.stream ? sf::codec::vorbis : sf::codec::pcm_s16,
                                   .sample_rate = sound.sample_rate,
                                   .channels = sound.channels,
                                   .reserved = 0,
                                   .frame_count = frames,
                                   .loop_start = loop_start,
                                   .loop_end = loop_end };
        asset::chunk_file::writer writer;
        writer.add_value( sf::chunk_info, info );
        std::vector<std::byte> encoded;
        if( settings.stream )
        {
            auto vorbis = encode_vorbis( sound, settings.quality );
            if( !vorbis )
            {
                return vorbis.error();
            }
            encoded = std::move( vorbis ).value();
            writer.add( sf::chunk_data, encoded );
            summary += "、ストリーミング(Vorbis)";
        }
        else
        {
            writer.add( sf::chunk_data, sound.samples );
        }
        if( loop_start != 0 || loop_end != frames )
        {
            summary += std::format( "、ループ {}〜{}", loop_start, loop_end );
        }
        return writer.finish( sf::magic, sf::version, id );
    }
}
