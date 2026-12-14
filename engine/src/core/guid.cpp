#include "ne/core/guid.h"

#if defined( _WIN32 )
#include <objbase.h>
#else
#include <random>
#endif

#include <cstring>

namespace ne
{
    guid guid::generate()
    {
        guid out;
#if defined( _WIN32 )
        GUID value = {};
        if( SUCCEEDED( CoCreateGuid( &value ) ) )
        {
            static_assert( sizeof( GUID ) == sizeof( guid ) );
            unsigned char bytes[ 16 ];
            std::memcpy( bytes, &value, sizeof( bytes ) );
            for( int i = 0; i < 8; ++i )
            {
                out.high = ( out.high << 8 ) | bytes[ i ];
                out.low = ( out.low << 8 ) | bytes[ i + 8 ];
            }
        }
#else
        // Windows 以外(ツールのテスト用)
        std::random_device device;
        std::mt19937_64 engine( ( static_cast<u64>( device() ) << 32 ) ^ device() );
        out.high = engine();
        out.low = engine();
#endif
        if( !out.valid() )
        {
            out.low = 1;   // 全ビット0は無効値なので避ける
        }
        return out;
    }

    std::optional<guid> guid::parse( std::string_view text ) noexcept
    {
        if( text.size() != 32 )
        {
            return std::nullopt;
        }

        guid out;
        for( std::size_t i = 0; i < 32; ++i )
        {
            const char c = text[ i ];
            u64 digit = 0;
            if( c >= '0' && c <= '9' )
            {
                digit = static_cast<u64>( c - '0' );
            }
            else if( c >= 'a' && c <= 'f' )
            {
                digit = static_cast<u64>( c - 'a' + 10 );
            }
            else if( c >= 'A' && c <= 'F' )
            {
                digit = static_cast<u64>( c - 'A' + 10 );
            }
            else
            {
                return std::nullopt;
            }

            u64& target = i < 16 ? out.high : out.low;
            target = ( target << 4 ) | digit;
        }

        if( !out.valid() )
        {
            return std::nullopt;
        }
        return out;
    }

    std::string guid::to_string() const
    {
        static constexpr char digits[] = "0123456789abcdef";
        std::string text( 32, '0' );
        for( int i = 0; i < 16; ++i )
        {
            text[ static_cast<std::size_t>( 15 - i ) ] = digits[ ( high >> ( i * 4 ) ) & 0xF ];
            text[ static_cast<std::size_t>( 31 - i ) ] = digits[ ( low >> ( i * 4 ) ) & 0xF ];
        }
        return text;
    }
}
