#include "ne/asset/extensions.h"
#include "ne/asset/meta_file.h"

#include "ne/core/file.h"
#include "ne/core/key_value.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"

#include <charconv>
#include <format>
#include <system_error>

namespace ne::asset
{
    result<meta_file> meta_file::load( const std::filesystem::path& path )
    {
        const result<std::string> text = read_text_file( path );
        if( !text )
        {
            return text.error();
        }
        auto parsed = parse( *text );
        if( !parsed )
        {
            return make_error( std::format( "{}: {}", path_to_generic_utf8( path ), parsed.error().message ) );
        }
        return parsed;
    }

    result<meta_file> meta_file::parse( std::string_view text )
    {
        meta_file meta;
        for( const key_value::line& l : key_value::lines( text ) )
        {
            if( !l.has_equal )
            {
                return make_error( std::format( "メタファイルの {} 行目に '=' がありません", l.number ) );
            }
            const std::string_view key = l.key;
            const std::string_view value = l.value;
            if( key == "guid" )
            {
                const auto asset_id = guid::parse( value );
                if( !asset_id )
                {
                    return make_error( std::format( "メタファイルの GUID が不正です: {}", value ) );
                }
                meta.m_id = *asset_id;
            }
            else if( key == "type" )
            {
                meta.m_type = std::string( value );
            }
            else
            {
                meta.m_settings.emplace_back( std::string( key ), std::string( value ) );
            }
        }

        if( !meta.m_id )
        {
            return make_error( "メタファイルに guid がありません" );
        }
        return meta;
    }

    std::string meta_file::serialize() const
    {
        std::string text = "# ne asset meta (元ファイルと一緒にバージョン管理してください)\n";
        text += std::format( "guid = {}\n", m_id.to_string() );
        text += std::format( "type = {}\n", m_type );
        for( const auto& [ key, value ] : m_settings )
        {
            text += std::format( "{} = {}\n", key, value );
        }
        return text;
    }

    std::string_view meta_file::get( std::string_view key, std::string_view fallback ) const
    {
        for( const auto& [ k, v ] : m_settings )
        {
            if( k == key )
            {
                return v;
            }
        }
        return fallback;
    }

    float meta_file::get_float( std::string_view key, float fallback ) const
    {
        const std::string_view text = get( key );
        if( text.empty() )
        {
            return fallback;
        }
        float value = fallback;
        const auto [ ptr, ec ] = std::from_chars( text.data(), text.data() + text.size(), value );
        if( ec != std::errc() || ptr != text.data() + text.size() )
        {
            log_warning( "メタファイルの {} の値が数値ではありません: {}", key, text );
            return fallback;
        }
        return value;
    }

    bool meta_file::get_bool( std::string_view key, bool fallback ) const
    {
        const std::string_view text = get( key );
        if( text == "true" || text == "1" )
        {
            return true;
        }
        if( text == "false" || text == "0" )
        {
            return false;
        }
        return fallback;
    }

    bool meta_file::set_default( std::string_view key, std::string_view value )
    {
        for( const auto& [ k, v ] : m_settings )
        {
            if( k == key )
            {
                return false;
            }
        }
        m_settings.emplace_back( std::string( key ), std::string( value ) );
        return true;
    }

    void meta_file::set( std::string_view key, std::string_view value )
    {
        for( auto& [ k, v ] : m_settings )
        {
            if( k == key )
            {
                v = std::string( value );
                return;
            }
        }
        m_settings.emplace_back( std::string( key ), std::string( value ) );
    }

    meta_file meta_file::without_editor_keys() const
    {
        meta_file copy = *this;
        std::erase_if( copy.m_settings, []( const auto& setting ) { return is_editor_key( setting.first ); } );
        return copy;
    }

    std::filesystem::path meta_path_for( const std::filesystem::path& source )
    {
        std::filesystem::path path = source;
        path += extensions::meta;
        return path;
    }
}
