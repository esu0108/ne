#include "ne/ui/virtual_list.h"

#include "ne/ui/interaction.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace ne::ui
{
    // --- 高さの和 ---

    void virtual_list::extent_tree::push_back( double v )
    {
        // 1 から数えた k 番が持つのは (k - lowbit(k), k] の和 = v + prefix( k - 1 ) - prefix( k - lowbit( k ) )
        const std::size_t k = m_values.size() + 1;
        const std::size_t low = k & ( ~k + 1 );
        m_values.push_back( v );
        m_tree.push_back( v + prefix( k - 1 ) - prefix( k - low ) );
    }

    void virtual_list::extent_tree::pop_back()
    {
        m_values.pop_back();   // k 番は k より前の値しか持たないので、最後を捨てるだけでよい
        m_tree.pop_back();
    }

    void virtual_list::extent_tree::set( std::size_t i, double v )
    {
        const double delta = v - m_values[ i ];
        if( delta == 0.0 )
        {
            return;
        }
        m_values[ i ] = v;
        for( std::size_t k = i + 1; k <= m_tree.size(); k += k & ( ~k + 1 ) )
        {
            m_tree[ k - 1 ] += delta;
        }
    }

    double virtual_list::extent_tree::prefix( std::size_t i ) const noexcept
    {
        double sum = 0.0;
        for( std::size_t k = std::min( i, m_tree.size() ); k > 0; k -= k & ( ~k + 1 ) )
        {
            sum += m_tree[ k - 1 ];
        }
        return sum;
    }

    std::size_t virtual_list::extent_tree::find( double offset ) const noexcept
    {
        const std::size_t n = m_tree.size();
        if( n == 0 )
        {
            return 0;
        }
        // prefix( pos ) <= offset となる一番大きな pos(高さはどれも 0 以上)
        std::size_t pos = 0;
        double remaining = offset;
        for( std::size_t step = std::bit_floor( n ); step > 0; step >>= 1 )
        {
            if( pos + step <= n && m_tree[ pos + step - 1 ] <= remaining )
            {
                pos += step;
                remaining -= m_tree[ pos - 1 ];
            }
        }
        return std::min( pos, n - 1 );
    }

    void virtual_list::extent_tree::rebuild( std::span<const double> values )
    {
        m_values.assign( values.begin(), values.end() );
        m_tree = m_values;
        for( std::size_t k = 1; k <= m_tree.size(); ++k )
        {
            const std::size_t parent = k + ( k & ( ~k + 1 ) );
            if( parent <= m_tree.size() )
            {
                m_tree[ parent - 1 ] += m_tree[ k - 1 ];
            }
        }
    }

    // --- 一覧 ---

    virtual_list::virtual_list( document& doc, node scroll, const virtual_list_options& options, create_function create, bind_function bind,
                                interaction* input )
        : m_doc( doc ), m_ui( input ), m_scroll( scroll ), m_options( options ),
          m_slots( doc, scroll, options.padding, options.item_classes, options.focusable_items, std::move( create ), std::move( bind ) )
    {
        m_following = options.stick_to_bottom;
        update_height();
        m_doc.add_component( *this );
    }

    virtual_list::~virtual_list()
    {
        m_doc.remove_component( *this );
    }

    double virtual_list::total_height() const noexcept
    {
        return m_count == 0 ? 0.0 : std::max( m_extents.prefix( physical( m_count ) ) - m_options.gap, 0.0 );
    }

    double virtual_list::offset_of( u32 index ) const noexcept
    {
        return m_extents.prefix( physical( std::min( index, m_count ) ) );
    }

    double virtual_list::height_of( u32 index ) const noexcept
    {
        return index < m_count ? m_extents.value( physical( index ) ) - m_options.gap : 0.0;
    }

    void virtual_list::update_height()
    {
        const double height = total_height();
        m_slots.set_content_height( static_cast<float>( height ) );
        m_statistics.height = height;
    }

    void virtual_list::set_count( u32 item_count )
    {
        if( item_count > m_count )
        {
            append( item_count - m_count );
            return;
        }
        while( m_count > item_count )
        {
            --m_count;
            m_extents.pop_back();
            m_measured.pop_back();
        }
        m_slots.release_from( m_count );
        update_height();
    }

    void virtual_list::append( u32 item_count )
    {
        for( u32 i = 0; i < item_count; ++i )
        {
            m_extents.push_back( extent( m_options.estimated_height ) );
            m_measured.push_back( 0 );
        }
        m_count += item_count;
        update_height();
    }

    void virtual_list::remove_front( u32 item_count )
    {
        item_count = std::min( item_count, m_count );
        if( item_count == 0 )
        {
            return;
        }
        // 捨てる前の分の高さだけ、見ている所を上へ(捨てた項目が見えていなければ、見ている項目は画面の同じ位置に残る)
        const double removed = m_extents.prefix( physical( item_count ) );
        for( u32 i = 0; i < item_count; ++i )
        {
            m_extents.set( physical( i ), 0.0 );   // 0 にして始まりをずらす(前の分の和は 0 のまま)
        }
        m_base += item_count;
        m_count -= item_count;
        for( virtual_slots::slot& s : m_slots.slots() )
        {
            if( s.index == no_item )
            {
                continue;
            }
            if( s.index < item_count )
            {
                m_slots.release( s );
            }
            else
            {
                s.index -= item_count;   // 中身は同じ(bind し直さない)。位置は place() で置き直す
            }
        }
        if( m_options.stick_to_bottom && m_following )
        {
            m_pin_bottom = true;
        }
        else
        {
            shift_scroll( -removed );
        }
        compact();
        update_height();
    }

    // 前から捨てた分が多くなったら、表を作り直して詰める
    void virtual_list::compact()
    {
        if( m_base < 4096 || m_base * 2 < m_extents.size() )
        {
            return;
        }
        std::vector<double> values( m_count );
        for( u32 i = 0; i < m_count; ++i )
        {
            values[ i ] = m_extents.value( physical( i ) );
        }
        m_measured.erase( m_measured.begin(), m_measured.begin() + m_base );
        m_extents.rebuild( values );
        m_base = 0;
    }

    void virtual_list::refresh( u32 index )
    {
        m_slots.refresh( index );
    }

    void virtual_list::refresh_all()
    {
        m_slots.refresh_all();
    }

    void virtual_list::shift_scroll( double delta )
    {
        m_pending_shift += delta;
    }

    void virtual_list::place( virtual_slots::slot& s )
    {
        const double top = offset_of( s.index );
        if( top != s.position.y || m_doc.layout( s.n ).display == display::none || m_doc.layout( s.n ).width != length::px( m_width ) )
        {
            s.position.y = top;
            layout_style& l = m_doc.edit_layout( s.n );
            l.display = display::flex;
            l.width = length::px( m_width );
            l.inset.left = m_options.padding.left;
            l.inset.top = m_options.padding.top + static_cast<float>( top );
        }
    }

    bool virtual_list::at_bottom() const noexcept
    {
        return m_doc.scroll( m_scroll ).y >= m_doc.scroll_range( m_scroll ).y - 1.0f;
    }

    void virtual_list::update( node focus )
    {
        m_focus = focus;
        m_statistics.binds = 0;   // このフレームの数(document::update() の中で並べ直した分も足す)
        m_statistics.measured = 0;
        place_items();
    }

    void virtual_list::place_items()
    {
        const float scale = std::max( m_doc.scale(), 1e-6f );
        apply_scroll_target();
        update_width( scale );
        if( m_width <= 0.0f || m_count == 0 )
        {
            m_slots.release_from( 0 );
            m_statistics.visible = 0;
            m_statistics.first = m_statistics.end = 0;
            update_height();
            return;
        }
        const auto [ first, end ] = visible_range( scale );
        assign_and_bind( first, end );
        update_height();
        m_statistics.first = first;
        m_statistics.end = end;
    }

    // 前の after_layout() で決めたスクロール(中身の高さを並べた後なので、スクロールの範囲は新しい)
    void virtual_list::apply_scroll_target()
    {
        const glm::vec2 offset = m_doc.scroll( m_scroll );
        float target_y = offset.y;
        if( m_target < m_count )
        {
            target_y = target_scroll( m_target, static_cast<scroll_align>( m_target_align ) );
        }
        else if( m_pin_bottom )
        {
            target_y = m_doc.scroll_range( m_scroll ).y;
        }
        else
        {
            target_y = static_cast<float>( offset.y + m_pending_shift );
            if( m_options.stick_to_bottom )
            {
                m_following = at_bottom();   // 自分でスクロールして一番下から離れたら追わない
            }
        }
        if( target_y != offset.y )
        {
            if( m_ui )
            {
                m_ui->shift_scroll( m_scroll, glm::vec2( 0.0f, target_y - offset.y ) );
            }
            else
            {
                m_doc.set_scroll( m_scroll, glm::vec2( offset.x, target_y ) );
            }
        }
        m_pin_bottom = false;
        m_pending_shift = 0.0;
    }

    // 中身の幅(並べる前なら 0。まだ割り当てない)。変わったら測った高さは見込みとして使う
    void virtual_list::update_width( float scale )
    {
        const float width = std::max( m_doc.bounds( m_slots.content() ).width() / scale - m_options.padding.horizontal(), 0.0f );
        if( width != m_width )
        {
            if( m_width > 0.0f )
            {
                std::fill( m_measured.begin(), m_measured.end(), u8{ 0 } );   // 折り返しが変わる
            }
            m_width = width;
        }
    }

    u32 virtual_list::index_at( double y ) const noexcept
    {
        const std::size_t p = m_extents.find( std::max( y, 0.0 ) );   // 前から捨てた分の和は 0
        return static_cast<u32>( std::clamp<std::size_t>( p, m_base, m_base + m_count - 1 ) - m_base );
    }

    // 見えている範囲の番号 [first, end)(中身の要素の内側の上端から。前後の余分を含む)
    std::pair<u32, u32> virtual_list::visible_range( float scale ) const
    {
        const virtual_slots::view_span span = m_slots.view( scale );
        const double top = span.top;
        const double bottom = top + span.height;
        const u32 first = index_at( top - m_options.overscan );
        const u32 end = std::min( index_at( bottom + m_options.overscan ) + 1, m_count );
        return { first, end };
    }

    // 範囲の外の要素を手放し(フォーカスのある項目は残す)、範囲の中で要素の無い番号に割り当て、置いて中身を書く
    void virtual_list::assign_and_bind( u32 first, u32 end )
    {
        layout_style item;
        item.position = position::absolute;
        item.width = length::px( std::max( m_width, 0.0f ) );
        m_slots.assign( first, end, m_focus, item );
        const virtual_slots::bind_counts counts = m_slots.bind( [ this ]( virtual_slots::slot& s ) { place( s ); } );
        m_statistics.slots = static_cast<u32>( m_slots.slots().size() );
        m_statistics.visible = counts.visible;
        m_statistics.binds += counts.binds;
    }

    bool virtual_list::after_layout()
    {
        if( !m_doc.alive( m_slots.content() ) || !measure() )
        {
            return false;
        }
        place_items();
        return true;
    }

    bool virtual_list::measure()
    {
        const float scale = std::max( m_doc.scale(), 1e-6f );
        const float width = std::max( m_doc.bounds( m_slots.content() ).width() / scale - m_options.padding.horizontal(), 0.0f );
        if( width != m_width )
        {
            // 幅が決まった・変わった: 割り当て直す。中身の高さが変わるので、一番下を追っているなら次の update() で一番下へ
            // (追うのをやめるのは自分でスクロールしたときだけ)
            m_pin_bottom = m_pin_bottom || ( m_options.stick_to_bottom && m_following );
            return width > 0.0f;
        }
        // 一番下を追っているのに一番下でない(中身の高さが変わった、前から捨てた): 一番下へ
        const bool following = m_options.stick_to_bottom && m_following;
        if( following && std::abs( m_doc.scroll( m_scroll ).y - m_doc.scroll_range( m_scroll ).y ) > 0.5f )
        {
            m_pin_bottom = true;
            return true;
        }
        if( m_count == 0 )
        {
            return false;
        }

        // 見えている一番上の項目(その上端の位置を保つ)
        const u32 anchor = index_at( m_slots.view( scale ).top );
        const double anchor_before = offset_of( anchor );

        // 高さを読む(並べた結果。並べていない要素(display: none)は飛ばす)
        bool changed = false;
        for( const virtual_slots::slot& s : m_slots.slots() )
        {
            if( s.index == no_item )
            {
                continue;
            }
            const double height = m_doc.bounds( s.n ).height() / scale;
            const u32 p = physical( s.index );
            const double next = extent( height );
            if( std::abs( m_extents.value( p ) - next ) > 0.01 )
            {
                m_extents.set( p, next );
                changed = true;
                ++m_statistics.measured;
            }
            m_measured[ p ] = 1;
        }
        if( !changed )
        {
            m_target = no_item;   // 測り終えた
            return false;
        }

        // 置き直す
        for( virtual_slots::slot& s : m_slots.slots() )
        {
            if( s.index != no_item )
            {
                place( s );
            }
        }
        update_height();
        if( m_target < m_count )
        {
            // scroll_to() の項目に合わせ続ける(次の update() で)
        }
        else if( following )
        {
            m_pin_bottom = true;
        }
        else
        {
            shift_scroll( offset_of( anchor ) - anchor_before );
        }
        return true;
    }

    float virtual_list::target_scroll( u32 index, scroll_align where ) const noexcept
    {
        const float scale = std::max( m_doc.scale(), 1e-6f );
        const rect view = m_doc.content_bounds( m_scroll );
        const double view_height = view.height() / scale;
        const double y = m_doc.scroll( m_scroll ).y;
        // 中身の要素の上端の、スクロールしていないときの位置(コンテナの内側から)
        const double content_top = ( m_doc.bounds( m_slots.content() ).min.y - view.min.y ) / scale + y + m_options.padding.top;
        const double item_top = content_top + offset_of( index );
        const double item_bottom = item_top + height_of( index );
        if( where == scroll_align::start || ( where == scroll_align::nearest && item_top < y ) )
        {
            return static_cast<float>( item_top );
        }
        if( where == scroll_align::end || ( where == scroll_align::nearest && item_bottom > y + view_height ) )
        {
            return static_cast<float>( item_bottom - view_height );
        }
        return static_cast<float>( y );
    }

    void virtual_list::scroll_to( u32 index, scroll_align where )
    {
        if( index >= m_count )
        {
            return;
        }
        // 見込みの高さの項目は測ると位置が変わるので、測り終えるまで update() で合わせ続ける。
        // nearest は最初に決めた端に合わせる(測り直しで行ったり来たりしないように)
        const float y = m_doc.scroll( m_scroll ).y;
        const float to = target_scroll( index, where );
        m_target = index;
        m_target_align = static_cast<u8>( where != scroll_align::nearest ? where : to < y ? scroll_align::start : to > y ? scroll_align::end : scroll_align::nearest );
        if( where == scroll_align::nearest && to == y )
        {
            m_target = no_item;   // 見えている
            return;
        }
        m_pin_bottom = false;
        m_pending_shift = 0.0;
        m_following = false;
    }

    void virtual_list::scroll_to_bottom()
    {
        m_pin_bottom = true;
        m_following = m_options.stick_to_bottom;
    }
}
