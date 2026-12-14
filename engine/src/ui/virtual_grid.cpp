#include "ne/ui/virtual_grid.h"

#include <algorithm>
#include <cmath>

namespace ne::ui
{
    virtual_grid::virtual_grid( document& doc, node scroll, const virtual_grid_options& options, create_function create, bind_function bind )
        : m_doc( doc ), m_scroll( scroll ), m_options( options ),
          m_slots( doc, scroll, options.padding, options.item_classes, options.focusable_items, std::move( create ), std::move( bind ) )
    {
        update_height();
    }

    void virtual_grid::set_count( u32 item_count )
    {
        if( item_count == m_count )
        {
            return;
        }
        m_count = item_count;
        m_slots.release_from( item_count );
        update_height();
    }

    void virtual_grid::refresh( u32 index )
    {
        m_slots.refresh( index );
    }

    void virtual_grid::refresh_all()
    {
        m_slots.refresh_all();
    }

    glm::vec2 virtual_grid::position_of( u32 index ) const noexcept
    {
        const u32 row = index / m_columns;
        const u32 column = index % m_columns;
        return glm::vec2( static_cast<float>( column ) * ( m_options.item_size.x + m_options.gap.x ), static_cast<float>( row ) * row_pitch() );
    }

    void virtual_grid::update_height()
    {
        const u32 rows = ( m_count + m_columns - 1 ) / m_columns;
        m_slots.set_content_height( rows == 0 ? 0.0f : static_cast<float>( rows ) * row_pitch() - m_options.gap.y );
    }

    void virtual_grid::place( virtual_slots::slot& s )
    {
        const glm::dvec2 p( position_of( s.index ) );
        if( p != s.position || m_doc.layout( s.n ).display == display::none )
        {
            s.position = p;
            layout_style& l = m_doc.edit_layout( s.n );
            l.display = display::flex;
            l.inset.left = m_options.padding.left + static_cast<float>( p.x );
            l.inset.top = m_options.padding.top + static_cast<float>( p.y );
        }
    }

    void virtual_grid::update( node focus )
    {
        const float scale = std::max( m_doc.scale(), 1e-6f );
        update_columns( scale );
        const auto [ first, end ] = visible_range( scale );
        layout_style item;
        item.position = position::absolute;
        item.width = length::px( m_options.item_size.x );
        item.height = length::px( m_options.item_size.y );
        m_slots.assign( first, end, focus, item );
        const virtual_slots::bind_counts counts = m_slots.bind( [ this ]( virtual_slots::slot& s ) { place( s ); } );
        m_statistics.slots = static_cast<u32>( m_slots.slots().size() );
        m_statistics.visible = counts.visible;
        m_statistics.binds = counts.binds;
        m_statistics.first = first;
        m_statistics.end = end;
    }

    // 列の数(中身の要素の幅から。まだ並べていなければ 1)。変わったら置き直す
    void virtual_grid::update_columns( float scale )
    {
        const float inner_width = m_doc.bounds( m_slots.content() ).width() / scale - m_options.padding.horizontal();
        const float fit = std::floor( ( inner_width + m_options.gap.x ) / std::max( m_options.item_size.x + m_options.gap.x, 1e-3f ) );
        const u32 fitted = fit >= 1.0f ? static_cast<u32>( fit ) : 1u;
        if( fitted != m_columns )
        {
            m_columns = fitted;
            update_height();
            m_slots.invalidate_positions();
        }
    }

    // 見えている範囲の番号 [first, end)(中身の要素の上端から。今のスクロールの量と前後の余分を含む)
    std::pair<u32, u32> virtual_grid::visible_range( float scale ) const
    {
        const virtual_slots::view_span span = m_slots.view( scale );
        const float top = span.top;
        const float bottom = top + span.height;
        const float pitch = row_pitch();
        const i64 first_row = static_cast<i64>( std::floor( top / pitch ) ) - m_options.overscan_rows;
        const i64 end_row = static_cast<i64>( std::ceil( bottom / pitch ) ) + m_options.overscan_rows;
        const u64 rows = ( static_cast<u64>( m_count ) + m_columns - 1 ) / m_columns;
        const u32 end = static_cast<u32>( std::min<u64>( static_cast<u64>( std::clamp<i64>( end_row, 0, static_cast<i64>( rows ) ) ) * m_columns, m_count ) );
        // 数を減らした直後は、スクロールが中身の外(最後の行より下)にあることがある。最後の行の途中で end が first を下回らないように
        const u32 first = static_cast<u32>( std::min<u64>( static_cast<u64>( std::clamp<i64>( first_row, 0, static_cast<i64>( rows ) ) ) * m_columns, end ) );
        return { first, end };
    }

    void virtual_grid::scroll_to( u32 index )
    {
        if( index >= m_count )
        {
            return;
        }
        const float scale = std::max( m_doc.scale(), 1e-6f );
        const rect view = m_doc.content_bounds( m_scroll );
        const float view_height = view.height() / scale;
        const glm::vec2 offset = m_doc.scroll( m_scroll );
        // 中身の要素の上端の、スクロールしていないときの位置(コンテナの内側から)
        const float content_top = ( m_doc.bounds( m_slots.content() ).min.y - view.min.y ) / scale + offset.y;
        const float item_top = content_top + m_options.padding.top + position_of( index ).y;
        const float item_bottom = item_top + m_options.item_size.y;
        float y = offset.y;
        if( item_top < y )
        {
            y = item_top;
        }
        else if( item_bottom > y + view_height )
        {
            y = item_bottom - view_height;
        }
        m_doc.set_scroll( m_scroll, glm::vec2( offset.x, y ) );
    }
}
