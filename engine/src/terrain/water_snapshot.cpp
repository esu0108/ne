#include "ne/terrain/water_snapshot.h"

#include <algorithm>
#include <utility>

namespace ne::terrain
{
    float water_snapshot::depth( u32 x, u32 z ) const noexcept
    {
        if( x >= m_samples_x || z >= m_samples_z )
        {
            return 0.0f;
        }
        const std::shared_ptr<const tile_depths>& t = m_tiles[ std::size_t( z / tile ) * m_tiles_x + x / tile ];
        return t ? ( *t )[ ( z % tile ) * tile + x % tile ] : 0.0f;
    }

    bool water_snapshot::fixed( u32 x, u32 z ) const noexcept
    {
        if( !m_fixed || x >= m_samples_x || z >= m_samples_z )
        {
            return false;
        }
        const std::size_t i = std::size_t( z ) * m_samples_x + x;
        return i / 32 < m_fixed->size() && ( ( ( *m_fixed )[ i / 32 ] >> ( i % 32 ) ) & 1u ) != 0;
    }

    float water_snapshot::level( u32 x, u32 z, float ground ) const noexcept
    {
        if( fixed( x, z ) )
        {
            return std::max( m_fixed_level, ground );
        }
        return ground + depth( x, z );
    }

    bool water_snapshot::wet( u32 x, u32 z, float ground ) const noexcept
    {
        if( fixed( x, z ) )
        {
            return m_fixed_level > ground;
        }
        return depth( x, z ) >= m_wet_depth;
    }

    water_snapshot_builder::water_snapshot_builder( u32 samples_x, u32 samples_z, float wet_depth, const water_snapshot* previous )
        : m_snapshot( std::make_shared<water_snapshot>() )
    {
        water_snapshot& s = *m_snapshot;
        s.m_samples_x = samples_x;
        s.m_samples_z = samples_z;
        s.m_tiles_x = ( samples_x + water_snapshot::tile - 1 ) / water_snapshot::tile;
        s.m_wet_depth = wet_depth;
        s.m_tiles.resize( std::size_t( s.m_tiles_x ) * ( ( samples_z + water_snapshot::tile - 1 ) / water_snapshot::tile ) );
        if( previous != nullptr && previous->m_tiles.size() == s.m_tiles.size() )
        {
            s.m_tiles = previous->m_tiles;
            s.m_fixed = previous->m_fixed;
            s.m_fixed_level = previous->m_fixed_level;
        }
    }

    void water_snapshot_builder::set_tile( u32 t, std::vector<float> depths )
    {
        const float wet = m_snapshot->m_wet_depth;
        const bool any = std::ranges::any_of( depths, [ wet ]( float d ) { return d >= wet; } );
        m_snapshot->m_tiles[ t ] = any ? std::make_shared<const water_snapshot::tile_depths>( std::move( depths ) ) : nullptr;
    }

    void water_snapshot_builder::clear_tile( u32 t ) { m_snapshot->m_tiles[ t ] = nullptr; }

    void water_snapshot_builder::set_fixed( std::shared_ptr<const std::vector<u32>> bits, float level )
    {
        m_snapshot->m_fixed = std::move( bits );
        m_snapshot->m_fixed_level = level;
    }

    std::shared_ptr<const water_snapshot> water_snapshot_builder::finish( u64 version )
    {
        m_snapshot->m_version = version;
        return std::exchange( m_snapshot, nullptr );
    }
}
