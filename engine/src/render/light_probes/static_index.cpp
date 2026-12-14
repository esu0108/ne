#include "render/light_probes/static_index.h"

namespace ne::render::light_probe_detail
{
    namespace
    {
        constexpr float coordinate_limit = 1.0e6f;   // 格子の番号を 21 ビットに収める
    }

    template <class F>
    void static_index::for_cells( glm::vec3 lo, glm::vec3 hi, F&& f )
    {
        const auto cell = []( float v ) { return static_cast<i64>( std::floor( std::clamp( v, -coordinate_limit, coordinate_limit ) / cell_size ) ); };
        const auto bits = []( i64 v ) { return static_cast<u64>( v + ( i64{ 1 } << 20 ) ) & ( ( u64{ 1 } << 21 ) - 1 ); };
        for( i64 z = cell( lo.z ); z <= cell( hi.z ); ++z )
        {
            for( i64 y = cell( lo.y ); y <= cell( hi.y ); ++y )
            {
                for( i64 x = cell( lo.x ); x <= cell( hi.x ); ++x )
                {
                    f( bits( x ) | ( bits( y ) << 21 ) | ( bits( z ) << 42 ) );
                }
            }
        }
    }

    void static_index::clear()
    {
        m_entries.clear();
        m_free.clear();
        m_by_value.clear();
        m_cells.clear();
        m_large.clear();
    }

    void static_index::add( const lpf::static_signature& s )
    {
        u32 id;
        if( !m_free.empty() )
        {
            id = m_free.back();
            m_free.pop_back();
            m_entries[ id ] = s;
        }
        else
        {
            id = static_cast<u32>( m_entries.size() );
            m_entries.push_back( s );
        }
        m_by_value[ s ].push_back( id );
        if( radius_of( s ) > large_radius )
        {
            m_large.push_back( id );
            return;
        }
        for_cells( center_of( s ) - radius_of( s ), center_of( s ) + radius_of( s ), [ & ]( u64 key ) { m_cells[ key ].push_back( id ); } );
    }

    void static_index::remove( const lpf::static_signature& s )
    {
        const auto it = m_by_value.find( s );
        if( it == m_by_value.end() )
        {
            return;
        }
        const u32 id = it->second.back();
        it->second.pop_back();
        if( it->second.empty() )
        {
            m_by_value.erase( it );
        }
        if( radius_of( s ) > large_radius )
        {
            std::erase( m_large, id );
        }
        else
        {
            for_cells( center_of( s ) - radius_of( s ), center_of( s ) + radius_of( s ), [ & ]( u64 key ) {
                if( const auto cell = m_cells.find( key ); cell != m_cells.end() )
                {
                    std::erase( cell->second, id );
                    if( cell->second.empty() )
                    {
                        m_cells.erase( cell );
                    }
                }
            } );
        }
        m_free.push_back( id );
    }

    std::vector<lpf::static_signature> static_index::query( const light_probe_bounds& box, float reach ) const
    {
        std::vector<u32> ids( m_large.begin(), m_large.end() );
        for_cells( box.min - reach, box.max + reach, [ & ]( u64 key ) {
            if( const auto cell = m_cells.find( key ); cell != m_cells.end() )
            {
                ids.insert( ids.end(), cell->second.begin(), cell->second.end() );
            }
        } );
        std::ranges::sort( ids );
        ids.erase( std::unique( ids.begin(), ids.end() ), ids.end() );   // 複数のセルにかかるもの
        std::vector<lpf::static_signature> out;
        for( const u32 id : ids )
        {
            const lpf::static_signature& s = m_entries[ id ];
            if( touches( box, center_of( s ), radius_of( s ) + reach ) )
            {
                out.push_back( s );
            }
        }
        std::ranges::sort( out, signature_less );
        return out;
    }
}
