#pragma once

// アセットの名前(元ファイルの置き場からの相対パス。区切りは '/'。ルートのフォルダは "")を扱う。
// アセットのパネル・asset_catalog・asset_files・開いている対象(動いたファイルに付いていく)が使う。ファイルシステムには触らない(名前の計算だけ)。
//
//   asset_path::parent( "models/props/box.glb" ) == "models/props"
//   asset_path::name( "models/props/box.glb" ) == "box.glb"
//   asset_path::join( "models", "box.glb" ) == "models/box.glb"、join( "", "box.glb" ) == "box.glb"
//   asset_path::is_inside( "models/props/box.glb", "models" )(folder 自身も含む。"" はすべて)
//   asset_path::rebase( "models/props/box.glb", "models", "meshes" ) == "meshes/props/box.glb"

#include "ne/core/utf8.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ne::editor
{
    // 動いた元ファイル(前 → 後。アセットの名前)
    using asset_moves = std::vector<std::pair<std::string, std::string>>;

    // 元ファイルかフォルダ(アセットのパネルで選んだもの)
    struct asset_item
    {
        std::string path;
        bool folder = false;
        friend bool operator==( const asset_item&, const asset_item& ) = default;
    };
}

namespace ne::editor::asset_path
{
    inline std::string_view parent( std::string_view path ) noexcept
    {
        const std::size_t slash = path.rfind( '/' );
        return slash == std::string_view::npos ? std::string_view() : path.substr( 0, slash );
    }

    inline std::string_view name( std::string_view path ) noexcept
    {
        const std::size_t slash = path.rfind( '/' );
        return slash == std::string_view::npos ? path : path.substr( slash + 1 );
    }

    inline std::string join( std::string_view folder, std::string_view child )
    {
        std::string out( folder );
        if( !out.empty() )
        {
            out += '/';
        }
        out += child;
        return out;
    }

    // path が folder か、その下
    inline bool is_inside( std::string_view path, std::string_view folder ) noexcept
    {
        if( folder.empty() )
        {
            return true;
        }
        return path.starts_with( folder ) && ( path.size() == folder.size() || path[ folder.size() ] == '/' );
    }

    // folder の下の path を to の下へ(is_inside( path, from ) のとき)
    inline std::string rebase( std::string_view path, std::string_view from, std::string_view to )
    {
        if( from.empty() )
        {
            return join( to, path );
        }
        std::string out( to );
        out += path.substr( from.size() );
        if( !out.empty() && out.front() == '/' )
        {
            out.erase( 0, 1 );   // to がルート
        }
        return out;
    }

    // moves の後の名前(動いていなければ同じ)
    inline std::string after( const asset_moves& moves, std::string_view path )
    {
        for( const auto& [ from, to ] : moves )
        {
            if( from == path )
            {
                return to;
            }
        }
        return std::string( path );
    }

    // moves の前の名前(動いていなければ同じ)
    inline std::string before( const asset_moves& moves, std::string_view path )
    {
        for( const auto& [ from, to ] : moves )
        {
            if( to == path )
            {
                return from;
            }
        }
        return std::string( path );
    }

    // file の、元ファイルの置き場からの相対の名前(置き場の外・空なら空)
    inline std::string of_file( const std::filesystem::path& source_root, const std::filesystem::path& file )
    {
        if( source_root.empty() || file.empty() )
        {
            return {};
        }
        const std::filesystem::path relative = file.lexically_normal().lexically_relative( source_root.lexically_normal() );
        std::string name = path_to_generic_utf8( relative );
        return relative.empty() || name == "." || name.starts_with( ".." ) ? std::string() : name;
    }

    // 名前に使えるか(区切りや Windows で使えない文字を含まない。"." と ".." も使えない)
    inline bool valid_name( std::string_view n ) noexcept
    {
        return !n.empty() && n != "." && n != ".." && n.find_first_of( "/\\:*?\"<>|" ) == std::string_view::npos;
    }
}
