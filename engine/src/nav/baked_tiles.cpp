#include "ne/nav/nav_mesh.h"

#include "detour.h"
#include "nnav_tiles.h"

#include <DetourAlloc.h>

#include <cstring>
#include <format>

namespace ne::nav
{
    result<void> baked_tiles::add( tile_coord at, std::span<const u8> data )
    {
        if( data.empty() )
        {
            remove( at );
            return {};
        }
        if( data.size() < sizeof( dtMeshHeader ) )
        {
            return make_error( "NavMesh のタイルのデータが短すぎます" );
        }
        dtMeshHeader header{};
        std::memcpy( &header, data.data(), sizeof( header ) );
        if( header.magic != DT_NAVMESH_MAGIC || header.version != DT_NAVMESH_VERSION )
        {
            return make_error( "NavMesh のタイルの形式が違います" );
        }
        if( header.x != at.x || header.y != at.z )
        {
            return make_error( std::format( "NavMesh のタイルの座標が合いません({}, {} に {}, {} のデータ)", at.x, at.z, header.x, header.y ) );
        }
        dtNavMesh& mesh = *m_mesh->mesh;
        if( static_cast<u32>( header.polyCount ) > static_cast<u32>( mesh.getParams()->maxPolys ) )
        {
            return make_error( std::format( "NavMesh のタイルの多角形が多すぎます({} 個。上限 {} 個)", header.polyCount, mesh.getParams()->maxPolys ) );
        }
        auto* copy = static_cast<unsigned char*>( dtAlloc( static_cast<int>( data.size() ), DT_ALLOC_PERM ) );
        if( copy == nullptr )
        {
            return make_error( "NavMesh のタイルのメモリを取れません" );
        }
        std::memcpy( copy, data.data(), data.size() );
        remove( at );
        if( dtStatusFailed( mesh.addTile( copy, static_cast<int>( data.size() ), DT_TILE_FREE_DATA, 0, nullptr ) ) )
        {
            dtFree( copy );
            return make_error( std::format( "NavMesh のタイル ({}, {}) を足せません(タイルの上限 {} 枚)", at.x, at.z, m_mesh->max_tiles ) );
        }
        m_sources.insert_or_assign( at, std::vector<u8>( data.begin(), data.end() ) );
        return {};
    }

    void baked_tiles::remove( tile_coord at )
    {
        if( const dtTileRef ref = m_mesh->mesh->getTileRefAt( at.x, at.z, 0 ); ref != 0 )
        {
            m_mesh->mesh->removeTile( ref, nullptr, nullptr );
        }
        m_sources.erase( at );
    }

    bool baked_tiles::has( tile_coord at ) const { return m_sources.contains( at ); }

    std::vector<tile_coord> baked_tiles::coords() const
    {
        std::vector<tile_coord> out;
        out.reserve( m_sources.size() );
        for( const auto& entry : m_sources )
        {
            out.push_back( entry.first );
        }
        return out;
    }

    void baked_tiles::write( nnav_tile_writer& w ) const
    {
        for( const auto& [ at, data ] : m_sources )
        {
            w.add( at, 0, data );
        }
    }

    result<void> baked_tiles::read( const nnav_tile_reader& r )
    {
        for( const nav_format::tile_record& record : r.records )
        {
            const auto data = r.bytes( record );
            if( !data || record.layer != 0 )
            {
                return make_error( "NavMesh のファイルのタイルが壊れています" );
            }
            if( auto added = add( { record.x, record.z }, *data ); !added )
            {
                return added;
            }
        }
        return {};
    }

    result<void> baked_tiles::copy_from( const baked_tiles& other )
    {
        for( const auto& [ at, data ] : other.m_sources )
        {
            if( auto added = add( at, data ); !added )
            {
                return added;
            }
        }
        return {};
    }
}
