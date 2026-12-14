#pragma once

// 三角形の辺を集め、共有する辺を 1 本にまとめる(メッシュのタブのワイヤーフレーム mesh_inspection と UV mesh_uv_view が使う)

#include "ne/core/types.h"

#include <algorithm>
#include <span>
#include <vector>

namespace ne::editor
{
    struct mesh_edge
    {
        u32 a = 0;   // 頂点の番号(a < b)
        u32 b = 0;
    };

    // 三角形のインデックス(3 つずつ)の辺。parts をまとめて重複を除き、頂点の番号の順に並べる
    inline std::vector<mesh_edge> unique_edges( std::span<const std::span<const u32>> parts )
    {
        std::vector<u64> keys;
        const auto add = [ &keys ]( u32 a, u32 b ) { keys.push_back( a < b ? ( u64( a ) << 32 ) | b : ( u64( b ) << 32 ) | a ); };
        for( const std::span<const u32> indices : parts )
        {
            for( std::size_t t = 0; t + 2 < indices.size(); t += 3 )
            {
                add( indices[ t ], indices[ t + 1 ] );
                add( indices[ t + 1 ], indices[ t + 2 ] );
                add( indices[ t + 2 ], indices[ t ] );
            }
        }
        std::ranges::sort( keys );
        keys.erase( std::unique( keys.begin(), keys.end() ), keys.end() );
        std::vector<mesh_edge> edges;
        edges.reserve( keys.size() );
        for( const u64 key : keys )
        {
            edges.push_back( { static_cast<u32>( key >> 32 ), static_cast<u32>( key & 0xFFFFFFFFu ) } );
        }
        return edges;
    }

    inline std::vector<mesh_edge> unique_edges( std::span<const u32> indices )
    {
        return unique_edges( std::span<const std::span<const u32>>( &indices, 1 ) );
    }
}
