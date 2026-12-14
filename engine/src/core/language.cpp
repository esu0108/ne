#include "ne/core/language.h"

namespace ne
{
    std::vector<std::string> language_fallbacks( std::string_view tag )
    {
        std::string normalized;
        normalized.reserve( tag.size() );
        for( const char c : tag )
        {
            normalized += c == '_' ? '-' : ( c >= 'A' && c <= 'Z' ? static_cast<char>( c - 'A' + 'a' ) : c );
        }
        while( !normalized.empty() && normalized.back() == '-' )
        {
            normalized.pop_back();
        }
        std::vector<std::string> out;
        while( !normalized.empty() )
        {
            out.push_back( normalized );
            const std::size_t dash = normalized.rfind( '-' );
            normalized.resize( dash == std::string::npos ? 0 : dash );
        }
        return out;
    }
}
