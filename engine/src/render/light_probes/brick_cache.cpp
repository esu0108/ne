#include "render/light_probes/brick_cache.h"

namespace ne::render::light_probe_detail
{
    u64 brick_cache::bytes_of( const entry& e ) noexcept
    {
        return e.probes.size() + e.accepted.size() * sizeof( lpf::static_signature );
    }

    void brick_cache::set_budget( u64 byte_count )
    {
        m_budget = byte_count;
        trim();
    }

    void brick_cache::keep_if_same( u64 key, const volume_shape& shape, light_probe_mode mode )
    {
        const auto it = m_volumes.find( key );
        if( it == m_volumes.end() || ( it->second.mode == mode && it->second.shape.matches( shape.world, shape.size, shape.counts ) ) )
        {
            return;
        }
        while( !it->second.bricks.empty() )
        {
            erase( it->second.bricks.begin()->second );   // 最後の 1 つでボリュームの分も消える
            if( !m_volumes.contains( key ) )
            {
                break;
            }
        }
    }

    void brick_cache::put( u64 key, const volume_shape& shape, light_probe_mode mode, u32 brick, entry value )
    {
        keep_if_same( key, shape, mode );
        erase( key, brick );
        if( m_budget == 0 || bytes_of( value ) > m_budget )
        {
            return;
        }
        const u64 byte_size = bytes_of( value );
        m_bytes += byte_size;
        m_order.push_front( { key, brick, std::move( value ), byte_size } );
        volume_entries& v = m_volumes.try_emplace( key, volume_entries{ .shape = shape, .mode = mode } ).first->second;
        v.bricks[ brick ] = m_order.begin();
        trim();
    }

    std::optional<brick_cache::entry> brick_cache::take( u64 key, u32 brick )
    {
        const auto v = m_volumes.find( key );
        if( v == m_volumes.end() )
        {
            return std::nullopt;
        }
        const auto it = v->second.bricks.find( brick );
        if( it == v->second.bricks.end() )
        {
            return std::nullopt;
        }
        entry value = std::move( it->second->value );
        erase( it->second );
        return value;
    }

    void brick_cache::erase( u64 key, u32 brick )
    {
        if( const auto v = m_volumes.find( key ); v != m_volumes.end() )
        {
            if( const auto it = v->second.bricks.find( brick ); it != v->second.bricks.end() )
            {
                erase( it->second );
            }
        }
    }

    void brick_cache::erase( order::iterator it )
    {
        const auto v = m_volumes.find( it->key );
        v->second.bricks.erase( it->brick );
        if( v->second.bricks.empty() )
        {
            m_volumes.erase( v );
        }
        m_bytes -= it->size;
        m_order.erase( it );
    }

    void brick_cache::trim()
    {
        while( m_bytes > m_budget && !m_order.empty() )
        {
            erase( std::prev( m_order.end() ) );
        }
    }
}
