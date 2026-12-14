#pragma once

// ne::nav の実装だけが読む: .nnav のタイルのチャンク(TILE と DATA。ne/nav/nav_format.h)を作る・読む

#include "ne/nav/nav_format.h"
#include "ne/nav/nav_types.h"

#include <cstddef>
#include <cstring>
#include <optional>
#include <span>
#include <vector>

namespace ne::nav
{
    // 書く: タイル(かレイヤー)を足していく
    struct nnav_tile_writer
    {
        std::vector<nav_format::tile_record> records;
        std::vector<std::byte> data;

        void add( tile_coord at, u32 layer, std::span<const u8> bytes )
        {
            records.push_back( { .x = at.x, .z = at.z, .layer = layer, .size = static_cast<u32>( bytes.size() ), .offset = data.size() } );
            const auto* p = reinterpret_cast<const std::byte*>( bytes.data() );
            data.insert( data.end(), p, p + bytes.size() );
        }
    };

    // 読む: 記録と、そのデータ(範囲の外なら無し)
    struct nnav_tile_reader
    {
        std::span<const nav_format::tile_record> records;
        std::span<const std::byte> data;

        std::optional<std::span<const u8>> bytes( const nav_format::tile_record& r ) const noexcept
        {
            if( r.offset > data.size() || r.size > data.size() - r.offset )
            {
                return std::nullopt;
            }
            return std::span( reinterpret_cast<const u8*>( data.data() + r.offset ), r.size );
        }
    };
}
