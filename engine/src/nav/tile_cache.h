#pragma once

// ne::nav の実装だけが読む: DetourTileCache(動く障害物でタイルを作り直す)に渡す部品

#include "detour_links.h"

#include <DetourTileCache.h>
#include <DetourNavMeshBuilder.h>
#include <DetourTileCacheBuilder.h>

#include <map>
#include <memory>
#include <vector>

namespace ne::nav
{
    // タイルの中間データ(layer)を FastLZ で縮める
    struct fastlz_compressor final : dtTileCacheCompressor
    {
        int maxCompressedSize( const int buffer_size ) override;
        dtStatus compress( const unsigned char* buffer, const int buffer_size, unsigned char* compressed, const int max_compressed_size,
                           int* compressed_size ) override;
        dtStatus decompress( const unsigned char* compressed, const int compressed_size, unsigned char* buffer, const int max_buffer_size,
                             int* buffer_size ) override;
    };

    // 作り直したタイルの多角形の flags(エリアが 0 でなければ通れる。障害物の中は 0)と、off-mesh link
    struct flags_from_areas final : dtTileCacheMeshProcess
    {
        void process( dtNavMeshCreateParams* params, unsigned char* poly_areas, unsigned short* poly_flags ) override;
        detour_links links;
    };

    struct tile_cache_deleter
    {
        void operator()( dtTileCache* cache ) const noexcept { dtFreeTileCache( cache ); }
    };

    // 中間データの番号(タイルと、その中のレイヤー)
    struct layer_key
    {
        tile_coord at;
        u32 layer = 0;
        friend auto operator<=>( const layer_key&, const layer_key& ) = default;
    };

    // obstacle_tiles が持つ
    struct obstacle_tiles::parts
    {
        dtTileCacheAlloc allocator;
        fastlz_compressor compressor;
        flags_from_areas process;
        std::unique_ptr<dtTileCache, tile_cache_deleter> cache;
        std::map<layer_key, std::vector<u8>> layers;   // 足したときのまま(.nnav に書く)
        std::vector<tile_coord> pending;               // 障害物の変化で作り直すタイル(終わったら changed で返す)
    };

    // DetourTileCache を作る(nav_mesh::create() が使う。tiles は 2 の累乗に切り上げたタイルの上限)
    result<std::unique_ptr<obstacle_tiles::parts>> create_tile_cache( const nav_mesh_desc& desc, u32 tiles );
}
