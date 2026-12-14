#include "ne/core/language_catalog.h"

#include "ne/core/language.h"

#include <algorithm>
#include <array>

namespace ne
{
    namespace
    {
        namespace catalog_data
        {
#include "ne/core/language_catalog_data.inc"
        }

        char lower( char c ) noexcept
        {
            return c >= 'A' && c <= 'Z' ? static_cast<char>( c - 'A' + 'a' ) : c;
        }

        bool equal_ignoring_case( std::string_view a, std::string_view b ) noexcept
        {
            return std::ranges::equal( a, b, []( char x, char y ) { return lower( x ) == lower( y ); } );
        }

        bool contains_ignoring_case( std::string_view text, std::string_view part ) noexcept
        {
            return !std::ranges::search( text, part, []( char x, char y ) { return lower( x ) == lower( y ); } ).empty();
        }
    }

    std::span<const catalog_font> catalog_fonts() noexcept
    {
        return catalog_data::fonts;
    }

    std::span<const catalog_language> catalog_languages() noexcept
    {
        return catalog_data::languages;
    }

    const catalog_font* find_catalog_font( std::string_view key ) noexcept
    {
        const auto found = std::ranges::find( catalog_data::fonts, key, &catalog_font::key );
        return found == std::end( catalog_data::fonts ) ? nullptr : &*found;
    }

    const catalog_language* find_catalog_language( std::string_view tag ) noexcept
    {
        const auto found = std::ranges::find_if( catalog_data::languages, [ tag ]( const catalog_language& l ) { return equal_ignoring_case( l.tag, tag ); } );
        return found == std::end( catalog_data::languages ) ? nullptr : &*found;
    }

    std::string license_file_name( const catalog_font& font )
    {
        std::string_view stem = font.file;
        if( const std::size_t dot = stem.rfind( '.' ); dot != std::string_view::npos )
        {
            stem = stem.substr( 0, dot );
        }
        return std::string( stem ) + ".OFL.txt";
    }

    std::vector<const catalog_font*> fonts_for_languages( std::span<const std::string> tags )
    {
        std::vector<bool> used( std::size( catalog_data::fonts ), false );
        used[ 0 ] = true;   // Noto Sans はいつも
        for( const std::string& tag : tags )
        {
            if( const catalog_language* language = find_catalog_language( tag ) )
            {
                if( const catalog_font* font = find_catalog_font( language->font ) )
                {
                    used[ static_cast<std::size_t>( font - std::data( catalog_data::fonts ) ) ] = true;
                }
            }
        }
        std::vector<const catalog_font*> out;
        for( std::size_t i = 0; i < used.size(); ++i )
        {
            if( used[ i ] )
            {
                out.push_back( &catalog_data::fonts[ i ] );
            }
        }
        return out;
    }

    std::string_view default_language( std::string_view os_language ) noexcept
    {
        for( const std::string& tag : language_fallbacks( os_language ) )
        {
            if( const catalog_language* language = find_catalog_language( tag ) )
            {
                return language->tag;
            }
            // 地域のタグ(zh-TW など)はフォントの言語から: その言語のフォントを使う最初の言語
            for( const catalog_font& font : catalog_data::fonts )
            {
                if( std::ranges::any_of( font.languages, [ & ]( std::string_view l ) { return equal_ignoring_case( l, tag ); } ) )
                {
                    const auto user = std::ranges::find( catalog_data::languages, font.key, &catalog_language::font );
                    if( user != std::end( catalog_data::languages ) )
                    {
                        return user->tag;
                    }
                }
            }
        }
        return "en";
    }

    bool language_matches( const catalog_language& language, std::string_view query ) noexcept
    {
        const auto space = []( char c ) { return c == ' ' || c == '\t'; };
        while( !query.empty() && space( query.front() ) )
        {
            query.remove_prefix( 1 );
        }
        while( !query.empty() && space( query.back() ) )
        {
            query.remove_suffix( 1 );
        }
        return query.empty() || contains_ignoring_case( language.tag, query ) || contains_ignoring_case( language.native_name, query ) ||
               contains_ignoring_case( language.english_name, query );
    }
}
