#include "ne/core/utf8.h"

namespace ne
{
    namespace
    {
        constexpr char32_t replacement = U'\xFFFD';

        constexpr bool is_surrogate( char32_t code ) noexcept { return code >= 0xD800 && code <= 0xDFFF; }

        // UTF-8 の at から 1 文字を読んで進める。正しくなければ U+FFFD を返し、壊れたバイトは次の文字として読み直す
        // (先頭のバイトごとに 2 バイト目の範囲を絞り、長すぎる表し方・サロゲート・U+10FFFF より上を弾く)
        char32_t decode_utf8( std::string_view text, std::size_t& at ) noexcept
        {
            const auto byte = [ & ]( std::size_t i ) { return static_cast<unsigned char>( text[ i ] ); };
            const unsigned char lead = byte( at++ );
            if( lead < 0x80 )
            {
                return lead;
            }
            std::size_t following = 0;
            char32_t code = 0;
            unsigned char low = 0x80;
            unsigned char high = 0xBF;
            if( lead >= 0xC2 && lead <= 0xDF )
            {
                following = 1;
                code = lead & 0x1F;
            }
            else if( lead >= 0xE0 && lead <= 0xEF )
            {
                following = 2;
                code = lead & 0x0F;
                low = lead == 0xE0 ? 0xA0 : 0x80;
                high = lead == 0xED ? 0x9F : 0xBF;
            }
            else if( lead >= 0xF0 && lead <= 0xF4 )
            {
                following = 3;
                code = lead & 0x07;
                low = lead == 0xF0 ? 0x90 : 0x80;
                high = lead == 0xF4 ? 0x8F : 0xBF;
            }
            else
            {
                return replacement;
            }
            for( ; following > 0; --following )
            {
                if( at >= text.size() || byte( at ) < low || byte( at ) > high )
                {
                    return replacement;
                }
                code = ( code << 6 ) | ( byte( at++ ) & 0x3F );
                low = 0x80;
                high = 0xBF;
            }
            return code;
        }

        void encode_utf8( char32_t code, std::string& out )
        {
            if( code < 0x80 )
            {
                out += static_cast<char>( code );
            }
            else if( code < 0x800 )
            {
                out += static_cast<char>( 0xC0 | ( code >> 6 ) );
                out += static_cast<char>( 0x80 | ( code & 0x3F ) );
            }
            else if( code < 0x10000 )
            {
                out += static_cast<char>( 0xE0 | ( code >> 12 ) );
                out += static_cast<char>( 0x80 | ( ( code >> 6 ) & 0x3F ) );
                out += static_cast<char>( 0x80 | ( code & 0x3F ) );
            }
            else
            {
                out += static_cast<char>( 0xF0 | ( code >> 18 ) );
                out += static_cast<char>( 0x80 | ( ( code >> 12 ) & 0x3F ) );
                out += static_cast<char>( 0x80 | ( ( code >> 6 ) & 0x3F ) );
                out += static_cast<char>( 0x80 | ( code & 0x3F ) );
            }
        }

        // 1 単位が 2 バイトなら UTF-16、4 バイトなら UTF-32
        template <class Char>
        constexpr bool is_utf16 = sizeof( Char ) == 2;

        template <class Char>
        std::basic_string<Char> from_utf8( std::string_view utf8 )
        {
            static_assert( sizeof( Char ) == 2 || sizeof( Char ) == 4 );
            std::basic_string<Char> out;
            out.reserve( utf8.size() );
            for( std::size_t at = 0; at < utf8.size(); )
            {
                const char32_t code = decode_utf8( utf8, at );
                if constexpr( is_utf16<Char> )
                {
                    if( code >= 0x10000 )   // サロゲートの組
                    {
                        out += static_cast<Char>( 0xD800 + ( ( code - 0x10000 ) >> 10 ) );
                        out += static_cast<Char>( 0xDC00 + ( ( code - 0x10000 ) & 0x3FF ) );
                        continue;
                    }
                }
                out += static_cast<Char>( code );
            }
            return out;
        }

        // 対になっていないサロゲートと、U+10FFFF より上は U+FFFD
        template <class Char>
        std::string to_utf8( std::basic_string_view<Char> text )
        {
            std::string out;
            out.reserve( text.size() );
            for( std::size_t at = 0; at < text.size(); ++at )
            {
                char32_t code = static_cast<char32_t>( text[ at ] );
                if constexpr( is_utf16<Char> )
                {
                    const bool pair = code <= 0xDBFF && at + 1 < text.size() && ( text[ at + 1 ] & 0xFC00 ) == 0xDC00;
                    if( code >= 0xD800 && pair )
                    {
                        code = 0x10000 + ( ( code - 0xD800 ) << 10 ) + ( static_cast<char32_t>( text[ ++at ] ) & 0x3FF );
                    }
                }
                encode_utf8( is_surrogate( code ) || code > 0x10FFFF ? replacement : code, out );
            }
            return out;
        }

        std::string to_string( const std::u8string& text )
        {
            return std::string( reinterpret_cast<const char*>( text.data() ), text.size() );
        }
    }

    std::u16string utf8_to_utf16( std::string_view utf8 ) { return from_utf8<char16_t>( utf8 ); }
    std::string utf16_to_utf8( std::u16string_view utf16 ) { return to_utf8( utf16 ); }

    std::wstring utf8_to_wide( std::string_view utf8 ) { return from_utf8<wchar_t>( utf8 ); }
    std::string wide_to_utf8( std::wstring_view wide ) { return to_utf8( wide ); }

    std::string path_to_utf8( const std::filesystem::path& path ) { return to_string( path.u8string() ); }
    std::string path_to_generic_utf8( const std::filesystem::path& path ) { return to_string( path.generic_u8string() ); }

    std::filesystem::path utf8_to_path( std::string_view utf8 )
    {
        return std::filesystem::path( std::u8string_view( reinterpret_cast<const char8_t*>( utf8.data() ), utf8.size() ) );
    }
}
