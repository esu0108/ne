#include "support/embedded_style_sheets.h"

#include "support/read_file.h"

#include "ne/core/utf8.h"

#include <algorithm>
#include <format>
#include <string_view>

namespace ne::test
{
    namespace
    {
        // スタイルシートらしい(セレクターか変数の行の後に { か : がある)。markup(<…>)・JSON・シェーダーは除く
        bool looks_like_style_sheet( std::string_view body )
        {
            if( body.find( '<' ) != std::string_view::npos || body.find( '{' ) == std::string_view::npos )
            {
                return false;
            }
            std::size_t begin = 0;
            while( begin < body.size() )
            {
                std::size_t end = body.find( '\n', begin );
                end = end == std::string_view::npos ? body.size() : end;
                std::string_view line = body.substr( begin, end - begin );
                line.remove_prefix( std::min( line.find_first_not_of( " \t" ), line.size() ) );
                if( ( line.starts_with( '.' ) || line.starts_with( '$' ) || line.starts_with( '@' ) ) && line.find_first_of( "{:" ) != std::string_view::npos )
                {
                    return true;
                }
                begin = end + 1;
            }
            return false;
        }

        std::size_t line_of( std::string_view source_text, std::size_t at )
        {
            return 1 + static_cast<std::size_t>( std::count( source_text.begin(), source_text.begin() + static_cast<std::ptrdiff_t>( at ), '\n' ) );
        }
    }

    embedded_style_sheet_scan scan_embedded_style_sheets( const std::filesystem::path& folder )
    {
        embedded_style_sheet_scan scan;
        std::vector<std::filesystem::path> sources;
        for( const auto& entry : std::filesystem::recursive_directory_iterator( folder ) )
        {
            const std::filesystem::path ext = entry.path().extension();
            if( entry.is_regular_file() && ( ext == ".cpp" || ext == ".h" ) )
            {
                sources.push_back( entry.path() );
            }
        }
        std::ranges::sort( sources );
        for( const std::filesystem::path& source : sources )
        {
            // コンパイラーと同じく改行を \n に揃える(Windows の CRLF のソースでも raw 文字列の中は \n)
            std::string text = read_text( source );
            std::erase( text, '\r' );
            const std::string_view source_text = text;
            const std::string name = path_to_generic_utf8( source.filename() );
            ++scan.files;
            // raw 文字列 R"区切り( … )区切り"
            for( std::size_t at = source_text.find( "R\"" ); at != std::string_view::npos; at = source_text.find( "R\"", at + 2 ) )
            {
                const std::size_t open = source_text.find( '(', at + 2 );
                if( open == std::string_view::npos || open - at - 2 > 16 )
                {
                    continue;
                }
                const std::string_view delimiter = source_text.substr( at + 2, open - at - 2 );
                if( delimiter.find_first_of( " \t\n\"\\)" ) != std::string_view::npos )
                {
                    continue;
                }
                const std::string close = std::format( "){}\"", delimiter );
                const std::size_t end = source_text.find( close, open + 1 );
                if( end == std::string_view::npos )
                {
                    continue;
                }
                const std::string_view body = source_text.substr( open + 1, end - open - 1 );
                const std::string where = std::format( "{}:{}", name, line_of( source_text, at ) );
                if( delimiter == "nss" )
                {
                    scan.sheets.push_back( { where, std::string( body ) } );
                }
                else if( looks_like_style_sheet( body ) )
                {
                    scan.misnamed.push_back( where );
                }
                at = end;
            }
        }
        return scan;
    }

    std::vector<std::filesystem::path> style_sheet_files( const std::filesystem::path& folder )
    {
        std::vector<std::filesystem::path> files;
        for( const auto& entry : std::filesystem::recursive_directory_iterator( folder ) )
        {
            if( entry.is_regular_file() && entry.path().extension() == ".nss" )
            {
                files.push_back( entry.path() );
            }
        }
        std::ranges::sort( files );
        return files;
    }
}
