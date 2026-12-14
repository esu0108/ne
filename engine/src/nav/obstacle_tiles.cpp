#include "ne/nav/nav_mesh.h"

#include "ne/core/overloaded.h"

#include "nnav_tiles.h"
#include "tile_cache.h"

#include <fastlz.h>

#include <DetourAlloc.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>

namespace ne::nav
{
    namespace
    {
        // 障害物の形を Detour の向きの箱に(エージェントの半径の分だけ広げる)
        void obstacle_bounds( const obstacle_shape& shape, float agent_radius, glm::vec3& lo, glm::vec3& hi )
        {
            std::visit( overloaded{ [ & ]( const cylinder_obstacle& c ) {
                                       const float r = c.radius + agent_radius;
                                       lo = c.bottom - glm::vec3( r, 0.0f, r );
                                       hi = c.bottom + glm::vec3( r, c.height, r );
                                   },
                                    [ & ]( const box_obstacle& b ) {
                                        const float cs = std::abs( std::cos( b.yaw ) );
                                        const float sn = std::abs( std::sin( b.yaw ) );
                                        const glm::vec3 h = b.half_extents + glm::vec3( agent_radius, 0.0f, agent_radius );
                                        const glm::vec3 extent( h.x * cs + h.z * sn, h.y, h.x * sn + h.z * cs );
                                        lo = b.center - extent;
                                        hi = b.center + extent;
                                    } },
                        shape );
        }

        // 箱に触れるタイルを、作り直すタイルに足す
        void mark_tiles( obstacle_tiles::parts& p, const float* lo, const float* hi )
        {
            dtCompressedTileRef touched[ 32 ];
            int count = 0;
            p.cache->queryTiles( lo, hi, touched, &count, 32 );
            for( int i = 0; i < count; ++i )
            {
                if( const dtCompressedTile* tile = p.cache->getTileByRef( touched[ i ] ); tile != nullptr && tile->header != nullptr )
                {
                    p.pending.push_back( { tile->header->tx, tile->header->ty } );
                }
            }
        }
    }

    // --- DetourTileCache の部品(tile_cache.h) ---

    int fastlz_compressor::maxCompressedSize( const int buffer_size ) { return static_cast<int>( static_cast<float>( buffer_size ) * 1.05f ) + 66; }

    dtStatus fastlz_compressor::compress( const unsigned char* buffer, const int buffer_size, unsigned char* compressed, const int, int* compressed_size )
    {
        *compressed_size = fastlz_compress( buffer, buffer_size, compressed );
        return DT_SUCCESS;
    }

    dtStatus fastlz_compressor::decompress( const unsigned char* compressed, const int compressed_size, unsigned char* buffer, const int max_buffer_size,
                                            int* buffer_size )
    {
        *buffer_size = fastlz_decompress( compressed, compressed_size, buffer, max_buffer_size );
        return *buffer_size <= 0 ? DT_FAILURE : DT_SUCCESS;
    }

    void flags_from_areas::process( dtNavMeshCreateParams* params, unsigned char* poly_areas, unsigned short* poly_flags )
    {
        for( int i = 0; i < params->polyCount; ++i )
        {
            poly_flags[ i ] = poly_areas[ i ] != not_walkable && poly_areas[ i ] < area_count ? walkable_flag : 0;
        }
        links.fill( *params );
    }

    result<std::unique_ptr<obstacle_tiles::parts>> create_tile_cache( const nav_mesh_desc& desc, u32 tiles )
    {
        const int border = static_cast<int>( std::ceil( desc.agent.radius / desc.settings.cell_size ) ) + 3;
        if( static_cast<int>( desc.settings.tile_size ) + border * 2 > 255 )
        {
            return make_error(
                std::format( "動く障害物の NavMesh のタイルが大きすぎます(tile_size {} + 外側 {} × 2 は 255 セルまで)", desc.settings.tile_size, border ) );
        }
        auto p = std::make_unique<obstacle_tiles::parts>();
        p->cache.reset( dtAllocTileCache() );
        dtTileCacheParams params{};
        params.orig[ 0 ] = desc.origin.x;
        params.orig[ 1 ] = desc.origin.y;
        params.orig[ 2 ] = desc.origin.z;
        params.cs = desc.settings.cell_size;
        params.ch = desc.settings.cell_height;
        params.width = static_cast<int>( desc.settings.tile_size );
        params.height = static_cast<int>( desc.settings.tile_size );
        params.walkableHeight = desc.agent.height;
        params.walkableRadius = desc.agent.radius;
        params.walkableClimb = desc.agent.max_climb;
        params.maxSimplificationError = desc.settings.max_simplification;
        params.maxTiles = static_cast<int>( tiles );
        params.maxObstacles = static_cast<int>( std::max( desc.settings.max_obstacles, 1u ) );
        if( !p->cache || dtStatusFailed( p->cache->init( &params, &p->allocator, &p->compressor, &p->process ) ) )
        {
            return make_error( "動く障害物の NavMesh を初期化できません" );
        }
        return p;
    }

    // --- obstacle_tiles ---

    obstacle_tiles::obstacle_tiles( nav_mesh::impl& mesh, std::unique_ptr<parts> p ) : m_mesh( &mesh ), m_parts( std::move( p ) ) {}
    obstacle_tiles::~obstacle_tiles() = default;

    result<void> obstacle_tiles::add_layer( tile_coord at, u32 layer, std::span<const u8> data )
    {
        dtTileCacheLayerHeader header{};
        if( data.size() < sizeof( header ) )
        {
            return make_error( "NavMesh の中間データが短すぎます" );
        }
        std::memcpy( &header, data.data(), sizeof( header ) );
        if( header.magic != DT_TILECACHE_MAGIC || header.version != DT_TILECACHE_VERSION || header.tx != at.x || header.ty != at.z ||
            header.tlayer != static_cast<int>( layer ) )
        {
            return make_error( std::format( "NavMesh の中間データ ({}, {}, レイヤー {}) の形式か座標が違います", at.x, at.z, layer ) );
        }
        auto* copy = static_cast<unsigned char*>( dtAlloc( static_cast<int>( data.size() ), DT_ALLOC_PERM ) );
        if( copy == nullptr )
        {
            return make_error( "NavMesh の中間データのメモリを取れません" );
        }
        std::memcpy( copy, data.data(), data.size() );
        if( dtStatusFailed( m_parts->cache->addTile( copy, static_cast<int>( data.size() ), DT_COMPRESSEDTILE_FREE_DATA, nullptr ) ) )
        {
            dtFree( copy );
            return make_error( std::format( "NavMesh の中間データ ({}, {}, レイヤー {}) を足せません(上限 {})", at.x, at.z, layer, m_mesh->max_tiles ) );
        }
        m_parts->layers.insert_or_assign( layer_key{ at, layer }, std::vector<u8>( data.begin(), data.end() ) );
        return {};
    }

    void obstacle_tiles::set_links( std::span<const off_mesh_link> all ) { m_parts->process.links.assign( all ); }

    bool obstacle_tiles::has( tile_coord at ) const
    {
        const auto found = m_parts->layers.lower_bound( layer_key{ at, 0 } );
        return found != m_parts->layers.end() && found->first.at == at;
    }

    std::vector<tile_coord> obstacle_tiles::coords() const
    {
        std::vector<tile_coord> out;
        for( const auto& entry : m_parts->layers )
        {
            if( out.empty() || out.back() != entry.first.at )
            {
                out.push_back( entry.first.at );
            }
        }
        return out;
    }

    void obstacle_tiles::write( nnav_tile_writer& w ) const
    {
        for( const auto& [ key, data ] : m_parts->layers )
        {
            w.add( key.at, key.layer, data );
        }
    }

    result<void> obstacle_tiles::read( const nnav_tile_reader& r )
    {
        for( const nav_format::tile_record& record : r.records )
        {
            const auto data = r.bytes( record );
            if( !data )
            {
                return make_error( "NavMesh のファイルの中間データが壊れています" );
            }
            if( auto added = add_layer( { record.x, record.z }, record.layer, *data ); !added )
            {
                return added;
            }
        }
        return build();
    }

    result<void> obstacle_tiles::copy_from( const obstacle_tiles& other )
    {
        for( const auto& [ key, data ] : other.m_parts->layers )
        {
            if( auto added = add_layer( key.at, key.layer, data ); !added )
            {
                return added;
            }
        }
        return build();
    }

    result<void> obstacle_tiles::build()
    {
        const tile_coord* last = nullptr;
        for( const auto& entry : m_parts->layers )
        {
            const tile_coord& at = entry.first.at;
            if( last != nullptr && *last == at )
            {
                continue;
            }
            last = &at;
            if( dtStatusFailed( m_parts->cache->buildNavMeshTilesAt( at.x, at.z, m_mesh->mesh.get() ) ) )
            {
                return make_error( std::format( "NavMesh のタイル ({}, {}) を中間データから作れません", at.x, at.z ) );
            }
        }
        return {};
    }

    result<obstacle_id> obstacle_tiles::add( const obstacle_shape& shape )
    {
        const float agent_radius = m_mesh->agent.radius;
        dtObstacleRef ref = 0;
        const dtStatus status = std::visit(
            overloaded{ [ & ]( const cylinder_obstacle& c ) { return m_parts->cache->addObstacle( &c.bottom.x, c.radius + agent_radius, c.height, &ref ); },
                        [ & ]( const box_obstacle& b ) {
                            const glm::vec3 half = b.half_extents + glm::vec3( agent_radius, 0.0f, agent_radius );
                            return m_parts->cache->addBoxObstacle( &b.center.x, &half.x, b.yaw, &ref );
                        } },
            shape );
        if( dtStatusFailed( status ) || ref == 0 )
        {
            return make_error( std::format( "NavMesh の障害物を足せません(上限 {} 個。1 回の更新で頼める数は 64 まで)", m_mesh->settings.max_obstacles ) );
        }
        glm::vec3 lo, hi;
        obstacle_bounds( shape, agent_radius, lo, hi );
        mark_tiles( *m_parts, &lo.x, &hi.x );
        return static_cast<obstacle_id>( ref );
    }

    void obstacle_tiles::remove( obstacle_id id )
    {
        if( id == 0 )
        {
            return;
        }
        if( const dtTileCacheObstacle* ob = m_parts->cache->getObstacleByRef( id ); ob != nullptr )
        {
            float lo[ 3 ], hi[ 3 ];
            m_parts->cache->getObstacleBounds( ob, lo, hi );
            mark_tiles( *m_parts, lo, hi );
        }
        m_parts->cache->removeObstacle( id );
    }

    bool obstacle_tiles::update( u32 max_tiles, std::vector<tile_coord>* changed )
    {
        parts& p = *m_parts;
        bool done = false;
        // 1 回目で頼みを受け取り(触れるタイルを並べる)、その後は 1 回に 1 枚作る
        for( u32 i = 0; i <= max_tiles && !done; ++i )
        {
            if( dtStatusFailed( p.cache->update( 0.0f, m_mesh->mesh.get(), &done ) ) )
            {
                break;
            }
        }
        if( done && !p.pending.empty() )
        {
            std::ranges::sort( p.pending );
            const auto [ first, last ] = std::ranges::unique( p.pending );
            p.pending.erase( first, last );
            if( changed != nullptr )
            {
                changed->insert( changed->end(), p.pending.begin(), p.pending.end() );
            }
            p.pending.clear();
        }
        return done;
    }
}
