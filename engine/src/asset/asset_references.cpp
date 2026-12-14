#include "ne/asset/asset_references.h"

#include "ne/asset/source_types.h"

#include "ne/core/file.h"
#include "ne/core/utf8.h"

#include <algorithm>
#include <iterator>

namespace ne::asset
{
    namespace
    {
        bool looks_like_asset( std::string_view name )
        {
            return !name.empty() && name.find_first_of( " \t\r\n" ) == std::string_view::npos && is_source_file( utf8_to_path( name ) );
        }

        // 識別子の文字(R" の前が識別子の続きなら生の文字列ではない)
        bool identifier_char( char c ) noexcept
        {
            return ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) || c == '_';
        }

        // 生の文字列の前置き(R・u8R・uR・UR・LR)
        bool raw_string_at( std::string_view code, std::size_t i )
        {
            if( code[ i ] != 'R' || i + 1 >= code.size() || code[ i + 1 ] != '"' )
            {
                return false;
            }
            std::size_t start = i;
            if( start >= 2 && code.substr( start - 2, 2 ) == "u8" )
            {
                start -= 2;
            }
            else if( start >= 1 && ( code[ start - 1 ] == 'u' || code[ start - 1 ] == 'U' || code[ start - 1 ] == 'L' ) )
            {
                start -= 1;
            }
            return start == 0 || !identifier_char( code[ start - 1 ] );
        }
    }

    bool is_code_file( const std::filesystem::path& path )
    {
        static constexpr std::string_view code_extensions[] = { ".cpp", ".cc", ".cxx", ".h", ".hpp", ".hh", ".inl" };
        return std::ranges::find( code_extensions, std::string_view( lower_extension( path ) ) ) != std::end( code_extensions );
    }

    std::vector<asset_name_in_text> find_asset_names( std::string_view code )
    {
        std::vector<asset_name_in_text> out;
        u32 line = 1;
        std::size_t i = 0;
        const auto at = [ & ]( std::size_t k ) { return k < code.size() ? code[ k ] : '\0'; };
        const auto lines_in = [ & ]( std::size_t from, std::size_t to ) {
            return static_cast<u32>( std::count( code.begin() + static_cast<std::ptrdiff_t>( from ), code.begin() + static_cast<std::ptrdiff_t>( to ), '\n' ) );
        };
        while( i < code.size() )
        {
            const char c = code[ i ];
            if( c == '\n' )
            {
                ++line;
                ++i;
            }
            else if( c == '/' && at( i + 1 ) == '/' )   // 行のコメント
            {
                while( i < code.size() && code[ i ] != '\n' )
                {
                    ++i;
                }
            }
            else if( c == '/' && at( i + 1 ) == '*' )   // ブロックのコメント
            {
                const std::size_t start = i;
                i += 2;
                while( i < code.size() && !( code[ i ] == '*' && at( i + 1 ) == '/' ) )
                {
                    ++i;
                }
                line += lines_in( start, i );
                i += 2;
            }
            else if( raw_string_at( code, i ) )
            {
                // 生の文字列: R"delim( … )delim"(数えない)
                const std::size_t open = code.find( '(', i + 2 );
                if( open == std::string_view::npos )
                {
                    break;
                }
                const std::string close = ")" + std::string( code.substr( i + 2, open - i - 2 ) ) + "\"";
                const std::size_t end = code.find( close, open + 1 );
                const std::size_t stop = end == std::string_view::npos ? code.size() : end + close.size();
                line += lines_in( i, stop );
                i = stop;
            }
            else if( c == '"' || c == '\'' )
            {
                // 文字列・文字のリテラル(エスケープを含むものは数えない)
                const u32 start_line = line;
                bool escaped = false;
                std::size_t k = i + 1;
                while( k < code.size() && code[ k ] != c && code[ k ] != '\n' )
                {
                    if( code[ k ] == '\\' )
                    {
                        escaped = true;
                        ++k;
                    }
                    ++k;
                }
                k = std::min( k, code.size() );
                if( c == '"' && !escaped && k < code.size() && code[ k ] == '"' )
                {
                    if( const std::string_view text = code.substr( i + 1, k - i - 1 ); looks_like_asset( text ) )
                    {
                        out.push_back( { .line = start_line, .name = std::string( text ) } );
                    }
                }
                const std::size_t stop = k < code.size() && code[ k ] == c ? k + 1 : k;   // 閉じていなければ行の終わりから続ける
                line += lines_in( i, stop );   // 行末の \ で続く文字列も
                i = stop;
            }
            else
            {
                ++i;
            }
        }
        return out;
    }

    std::vector<std::filesystem::path> code_files( std::span<const std::filesystem::path> folders )
    {
        std::vector<std::filesystem::path> files;
        for( const std::filesystem::path& folder : folders )
        {
            std::error_code ec;
            for( const auto& item : std::filesystem::recursive_directory_iterator( folder, ec ) )
            {
                if( item.is_regular_file() && is_code_file( item.path() ) )
                {
                    files.push_back( item.path() );
                }
            }
        }
        std::ranges::sort( files );
        return files;
    }

    std::vector<asset_reference> find_asset_references( std::span<const std::filesystem::path> folders )
    {
        std::vector<asset_reference> out;
        for( const std::filesystem::path& file : code_files( folders ) )
        {
            for( asset_name_in_text& found : find_asset_names( read_text_file( file ).value_or( std::string() ) ) )
            {
                out.push_back( { .file = file, .line = found.line, .name = std::move( found.name ) } );
            }
        }
        return out;
    }

    std::vector<asset_reference> find_missing_asset_references( std::span<const std::filesystem::path> folders,
                                                                const std::filesystem::path& source_root )
    {
        std::vector<asset_reference> out = find_asset_references( folders );
        std::erase_if( out, [ & ]( const asset_reference& r ) {
            std::error_code ec;
            return std::filesystem::is_regular_file( source_root / utf8_to_path( r.name ), ec );
        } );
        return out;
    }
}
