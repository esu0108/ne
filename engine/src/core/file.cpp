#include "ne/core/file.h"

#include "ne/core/utf8.h"

#include <format>
#include <fstream>
#include <system_error>

namespace ne
{
    namespace
    {
        template <class Container>
        result<Container> read_whole( const std::filesystem::path& path )
        {
            std::ifstream file( path, std::ios::binary | std::ios::ate );
            if( !file )
            {
                return make_error( std::format( "ファイルを開けません: {}", path_to_generic_utf8( path ) ) );
            }
            const std::streamoff size = file.tellg();
            if( size < 0 )
            {
                return make_error( std::format( "ファイルの大きさが分かりません: {}", path_to_generic_utf8( path ) ) );
            }
            Container data( static_cast<std::size_t>( size ), typename Container::value_type{} );
            file.seekg( 0 );
            if( !data.empty() && !file.read( reinterpret_cast<char*>( data.data() ), size ) )
            {
                return make_error( std::format( "ファイルを読めません: {}", path_to_generic_utf8( path ) ) );
            }
            return data;
        }
    }

    result<std::vector<std::byte>> read_binary_file( const std::filesystem::path& path )
    {
        return read_whole<std::vector<std::byte>>( path );
    }

    result<std::string> read_text_file( const std::filesystem::path& path )
    {
        return read_whole<std::string>( path );
    }

    result<void> write_file_atomically( const std::filesystem::path& path, std::span<const std::byte> data )
    {
        std::error_code ec;
        if( path.has_parent_path() )
        {
            std::filesystem::create_directories( path.parent_path(), ec );
            if( ec )
            {
                return make_error( std::format( "フォルダを作れません: {}({})", path_to_generic_utf8( path.parent_path() ), ec.message() ) );
            }
        }
        std::filesystem::path temporary = path;
        temporary += ".saving";
        {
            std::ofstream file( temporary, std::ios::binary | std::ios::trunc );
            if( file && !data.empty() )
            {
                file.write( reinterpret_cast<const char*>( data.data() ), static_cast<std::streamsize>( data.size() ) );
            }
            file.flush();
            if( !file )
            {
                file.close();
                std::filesystem::remove( temporary, ec );
                return make_error( std::format( "ファイルに書けません: {}", path_to_generic_utf8( temporary ) ) );
            }
        }
        std::filesystem::rename( temporary, path, ec );
        if( ec )
        {
            std::filesystem::remove( temporary, ec );
            return make_error( std::format( "ファイルを置き換えられません: {}", path_to_generic_utf8( path ) ) );
        }
        return {};
    }

    result<void> write_file_atomically( const std::filesystem::path& path, std::string_view text )
    {
        return write_file_atomically( path, std::as_bytes( std::span( text.data(), text.size() ) ) );
    }
}
