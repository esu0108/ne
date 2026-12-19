#include "ne/terrain/cell_paint.h"

#include <algorithm>

namespace ne::terrain
{
    cell_paint::cell_paint( const cell_paint_desc& paint_desc ) : m_desc( paint_desc )
    {
        m_row_pitch = ( paint_desc.cells_x + 3u ) & ~3u;
        m_values.assign( std::size_t( m_row_pitch ) * paint_desc.cells_z, 0 );
        m_dirty.assign( paint_desc.cells_z, 0 );
        m_reset = true;
    }

    u8 cell_paint::get( u32 x, u32 z ) const noexcept
    {
        return x < m_desc.cells_x && z < m_desc.cells_z ? m_values[ std::size_t( z ) * m_row_pitch + x ] : u8( 0 );
    }

    void cell_paint::set( u32 x, u32 z, u8 value )
    {
        if( x >= m_desc.cells_x || z >= m_desc.cells_z )
        {
            return;
        }
        u8& cell = m_values[ std::size_t( z ) * m_row_pitch + x ];
        if( cell == value )
        {
            return;
        }
        cell = value;
        if( !m_reset && m_dirty[ z ] == 0 )
        {
            m_dirty[ z ] = 1;
            m_dirty_rows.push_back( z );
        }
    }

    cell_paint_changes cell_paint::take_changes()
    {
        cell_paint_changes changes;
        changes.reset = m_reset;
        if( !m_reset )
        {
            std::ranges::sort( m_dirty_rows );
            changes.rows = std::move( m_dirty_rows );
        }
        for( const u32 z : changes.rows )
        {
            m_dirty[ z ] = 0;
        }
        m_dirty_rows.clear();
        m_reset = false;
        return changes;
    }
}
