#include "ne/terrain/water_tiles.h"

#include "ne/core/assert.h"

#include <algorithm>

namespace ne::terrain
{
    water_tiles::water_tiles( u32 sample_count_x, u32 sample_count_z )
        : m_samples_x( sample_count_x ),
          m_samples_z( sample_count_z ),
          m_tiles_x( ( sample_count_x + tile - 1 ) / tile ),
          m_tiles_z( ( sample_count_z + tile - 1 ) / tile ),
          m_slot( std::size_t( m_tiles_x ) * m_tiles_z, no_slot )
    {
    }

    u32 water_tiles::awake_count() const noexcept
    {
        u32 n = 0;
        for( const u32 t : m_live )
        {
            n += m_sleep[ m_slot[ t ] ].asleep ? 0u : 1u;
        }
        return n;
    }

    void water_tiles::set_source_tiles( std::vector<u32> tiles )
    {
        std::ranges::sort( tiles );
        tiles.erase( std::unique( tiles.begin(), tiles.end() ), tiles.end() );
        m_source_tiles = std::move( tiles );
        wake_all();
    }

    void water_tiles::set_shore_tiles( std::vector<u32> tiles )
    {
        std::ranges::sort( tiles );
        tiles.erase( std::unique( tiles.begin(), tiles.end() ), tiles.end() );
        m_shore_tiles = std::move( tiles );
    }

    void water_tiles::set_excluded( std::vector<u8> excluded )
    {
        NE_ASSERT( excluded.empty() || excluded.size() == m_slot.size() );
        m_excluded = excluded.size() == m_slot.size() ? std::move( excluded ) : std::vector<u8>{};
        if( m_excluded.empty() )
        {
            return;
        }
        for( const u32 t : std::vector<u32>( m_live ) )
        {
            if( m_excluded[ t ] )
            {
                release( t );
            }
        }
    }

    u32 water_tiles::take( u32 t, bool* fresh )
    {
        if( fresh != nullptr )
        {
            *fresh = m_slot[ t ] == no_slot;
        }
        if( m_slot[ t ] != no_slot )
        {
            return m_slot[ t ];
        }
        u32 s = 0;
        if( !m_free.empty() )
        {
            s = m_free.back();
            m_free.pop_back();
        }
        else
        {
            s = static_cast<u32>( m_status.size() );
            m_status.emplace_back();
            m_sleep.emplace_back();
            m_generation.push_back( 0 );
        }
        ++m_generation[ s ];
        m_status[ s ] = {};
        m_sleep[ s ] = {};
        m_slot[ t ] = s;
        m_live.insert( std::ranges::lower_bound( m_live, t ), t );
        ++m_live_version;
        return s;
    }

    void water_tiles::release( u32 t )
    {
        if( m_slot[ t ] == no_slot )
        {
            return;
        }
        m_free.push_back( m_slot[ t ] );
        m_slot[ t ] = no_slot;
        m_released.push_back( t );
        m_live.erase( std::ranges::lower_bound( m_live, t ) );
        ++m_live_version;
    }

    void water_tiles::clear()
    {
        for( const u32 t : std::vector<u32>( m_live ) )
        {
            release( t );
        }
        m_awake.clear();
    }

    std::vector<u32> water_tiles::keep_ring( u32 radius )
    {
        std::vector<u8> wanted( m_slot.size(), 0 );
        const auto want_around = [ & ]( u32 t ) {
            const u32 tx = t % m_tiles_x;
            const u32 tz = t / m_tiles_x;
            for( u32 z = tz > radius ? tz - radius : 0; z <= std::min( tz + radius, m_tiles_z - 1 ); ++z )
            {
                for( u32 x = tx > radius ? tx - radius : 0; x <= std::min( tx + radius, m_tiles_x - 1 ); ++x )
                {
                    wanted[ z * m_tiles_x + x ] = 1;
                }
            }
        };
        for( const u32 t : m_live )
        {
            if( m_status[ m_slot[ t ] ].wet )
            {
                want_around( t );
            }
        }
        for( const u32 t : m_source_tiles )
        {
            want_around( t );
        }
        for( const u32 t : m_shore_tiles )
        {
            wanted[ t ] = 1;
        }
        for( const u32 t : std::vector<u32>( m_live ) )
        {
            if( !wanted[ t ] || ( !m_excluded.empty() && m_excluded[ t ] ) )
            {
                release( t );
            }
        }
        std::vector<u32> taken;
        for( u32 t = 0; t < wanted.size(); ++t )
        {
            if( wanted[ t ] && m_slot[ t ] == no_slot && ( m_excluded.empty() || !m_excluded[ t ] ) )
            {
                take( t );
                taken.push_back( t );
            }
        }
        return taken;
    }

    void water_tiles::collect_awake()
    {
        m_awake.clear();
        for( const u32 t : m_live )
        {
            if( !m_sleep[ m_slot[ t ] ].asleep )
            {
                m_awake.push_back( t );
            }
        }
    }

    double water_tiles::sleeping_drain() const noexcept
    {
        double sum = 0.0;
        for( const u32 t : m_live )
        {
            const u32 s = m_slot[ t ];
            sum += m_sleep[ s ].asleep ? double( m_status[ s ].drain ) : 0.0;
        }
        return sum;
    }

    std::vector<water_tile_report> water_tiles::report() const
    {
        std::vector<water_tile_report> out;
        out.reserve( m_live.size() );
        for( const u32 t : m_live )
        {
            const u32 s = m_slot[ t ];
            out.push_back( { .tile = t,
                             .awake = !m_sleep[ s ].asleep,
                             .source = std::ranges::find( m_source_tiles, t ) != m_source_tiles.end(),
                             .shore = std::ranges::find( m_shore_tiles, t ) != m_shore_tiles.end(),
                             .calm = m_sleep[ s ].calm,
                             .wakes = m_sleep[ s ].wakes,
                             .status = m_status[ s ] } );
        }
        return out;
    }

    void water_tiles::wake_tile( u32 t )
    {
        if( m_slot[ t ] != no_slot )
        {
            sleep_state& sleep = m_sleep[ m_slot[ t ] ];
            sleep = { .asleep = false, .calm = 0.0f, .wakes = sleep.wakes + 1 };
        }
    }

    void water_tiles::wake( sample_rect rect )
    {
        if( rect.empty() || m_tiles_x == 0 )
        {
            return;
        }
        const u32 tx0 = rect.x0 / tile > 0 ? rect.x0 / tile - 1 : 0;
        const u32 tz0 = rect.z0 / tile > 0 ? rect.z0 / tile - 1 : 0;
        const u32 tx1 = std::min( ( rect.x1 + tile - 1 ) / tile + 1, m_tiles_x );
        const u32 tz1 = std::min( ( rect.z1 + tile - 1 ) / tile + 1, m_tiles_z );
        for( u32 tz = tz0; tz < tz1; ++tz )
        {
            for( u32 tx = tx0; tx < tx1; ++tx )
            {
                wake_tile( tz * m_tiles_x + tx );
            }
        }
    }

    void water_tiles::wake_all()
    {
        for( const u32 t : m_live )
        {
            wake_tile( t );
        }
    }

    void water_tiles::finish_step( float dt, const water_sleep_settings& settings, std::span<const u32> tiles )
    {
        for( const u32 t : tiles )
        {
            if( m_slot[ t ] == no_slot || m_status[ m_slot[ t ] ].change <= settings.wake_rate )
            {
                continue;
            }
            const u32 tx = t % m_tiles_x;
            const u32 tz = t / m_tiles_x;
            for( u32 z = tz > 0 ? tz - 1 : 0; z <= std::min( tz + 1, m_tiles_z - 1 ); ++z )
            {
                for( u32 x = tx > 0 ? tx - 1 : 0; x <= std::min( tx + 1, m_tiles_x - 1 ); ++x )
                {
                    wake_tile( z * m_tiles_x + x );
                }
            }
        }
        for( const u32 t : tiles )
        {
            const u32 s = m_slot[ t ];
            if( s == no_slot )
            {
                continue;
            }
            sleep_state& sleep = m_sleep[ s ];
            sleep.calm = m_status[ s ].change < settings.sleep_rate ? sleep.calm + dt : 0.0f;
            sleep.asleep = sleep.calm >= settings.sleep_after;
        }
    }
}
