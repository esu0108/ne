#include "ne/project/recent.h"

#include "ne/core/utf8.h"

#include <algorithm>
#include <format>
#include <fstream>

namespace ne::project
{
    namespace
    {
        // 同じフォルダか(絶対パスにして、. や .. を除いて比べる)
        std::filesystem::path normalized( const std::filesystem::path& folder )
        {
            std::error_code ec;
            std::filesystem::path absolute = std::filesystem::absolute( folder, ec );
            return ( ec ? folder : absolute ).lexically_normal();
        }
    }

    std::vector<std::filesystem::path> load_recent( const std::filesystem::path& file )
    {
        std::vector<std::filesystem::path> folders;
        std::ifstream in( file, std::ios::binary );
        std::string line;
        while( in && std::getline( in, line ) )
        {
            if( !line.empty() && line.back() == '\r' )
            {
                line.pop_back();
            }
            if( line.empty() || folders.size() >= recent_limit )
            {
                continue;
            }
            const std::filesystem::path folder = utf8_to_path( line );
            const auto same = [ & ]( const std::filesystem::path& f ) { return normalized( f ) == normalized( folder ); };
            if( std::ranges::none_of( folders, same ) )   // 新しい順に並んでいるので、先にあるものを残す
            {
                folders.push_back( folder );
            }
        }
        return folders;
    }

    result<void> save_recent( const std::filesystem::path& file, std::span<const std::filesystem::path> folders )
    {
        std::error_code ec;
        std::filesystem::create_directories( file.parent_path(), ec );
        std::ofstream out( file, std::ios::binary | std::ios::trunc );
        for( std::size_t i = 0; i < folders.size() && i < recent_limit; ++i )
        {
            out << path_to_utf8( folders[ i ] ) << '\n';
        }
        if( !out )
        {
            return make_error( std::format( "最近のプロジェクトを書けません: {}", path_to_utf8( file ) ) );
        }
        return {};
    }

    std::vector<std::filesystem::path> add_recent( std::span<const std::filesystem::path> folders, const std::filesystem::path& folder )
    {
        const std::filesystem::path added = normalized( folder );
        std::vector<std::filesystem::path> out = { added };
        for( const std::filesystem::path& f : folders )
        {
            if( normalized( f ) != added && out.size() < recent_limit )
            {
                out.push_back( f );
            }
        }
        return out;
    }
}
