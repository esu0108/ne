#include "ne/ui/virtual_slots.h"

#include <utility>

namespace ne::ui
{
    virtual_slots::virtual_slots( document& doc, node scroll, edges padding, std::string_view item_classes, bool focusable_items,
                                  create_function create, bind_function binder )
        : m_doc( doc ), m_scroll( scroll ), m_padding( padding ), m_item_classes( item_classes ), m_focusable_items( focusable_items ),
          m_create( std::move( create ) ), m_bind( std::move( binder ) )
    {
        // 中身の要素: コンテナの幅いっぱい、高さはすべての項目の分(スクロールの範囲になる)。項目はこの中に absolute で置く
        layout_style content_layout;
        content_layout.width = length::percent( 100.0f );
        content_layout.flex_shrink = 0.0f;
        content_layout.align_self = align::start;
        content_layout.padding = padding;
        m_content = m_doc.create( scroll, content_layout );
        m_doc.edit_visual( m_content ).hit_testable = false;   // 項目の間はコンテナ(スクロール)に届ける
    }

    virtual_slots::~virtual_slots()
    {
        m_doc.destroy( m_content );
    }

    virtual_slots::view_span virtual_slots::view( float scale ) const noexcept
    {
        const rect box = m_doc.content_bounds( m_scroll );
        return { .top = ( box.min.y - m_doc.bounds( m_content ).min.y ) / scale - m_padding.top, .height = box.height() / scale };
    }

    void virtual_slots::set_content_height( float height )
    {
        if( height != m_height )
        {
            m_height = height;
            m_doc.edit_layout( m_content ).height = length::px( height + m_padding.vertical() );
        }
    }

    void virtual_slots::assign( u32 first, u32 end, node focus, const layout_style& item_layout )
    {
        // 範囲の外の要素を手放す(フォーカスのある要素は残す)
        const node focused_slot = slot_containing( focus );
        m_assigned.assign( end - first, -1 );
        for( slot& s : m_slots )
        {
            if( s.index == no_item )
            {
                continue;
            }
            if( s.index >= first && s.index < end )
            {
                m_assigned[ s.index - first ] = static_cast<int>( &s - m_slots.data() );
            }
            else if( s.n != focused_slot )
            {
                release( s );
            }
        }
        // 範囲の中で要素の無い番号に割り当てる
        for( u32 index = first; index < end; ++index )
        {
            if( m_assigned[ index - first ] >= 0 )
            {
                continue;
            }
            const u32 i = take_slot( item_layout );
            slot& s = m_slots[ i ];
            s.index = index;
            s.dirty = true;
            s.reassigned = true;
            s.position = glm::dvec2( -1.0 );
        }
    }

    u32 virtual_slots::take_slot( const layout_style& item_layout )
    {
        if( !m_free.empty() )
        {
            const u32 i = m_free.back();
            m_free.pop_back();
            return i;
        }
        visual_style v;
        v.focusable = m_focusable_items;
        const node n = m_doc.create( m_content, m_item_classes, item_layout, v );
        if( m_create )
        {
            m_create( m_doc, n );
        }
        m_slots.push_back( { .n = n } );
        return static_cast<u32>( m_slots.size() - 1 );
    }

    void virtual_slots::release( slot& s )
    {
        s.index = no_item;
        s.dirty = false;
        m_doc.edit_layout( s.n ).display = display::none;   // 消さずに取っておく(次に見えた項目に使う)
        m_free.push_back( static_cast<u32>( &s - m_slots.data() ) );
    }

    void virtual_slots::release_from( u32 count )
    {
        for( slot& s : m_slots )
        {
            if( s.index != no_item && s.index >= count )
            {
                release( s );
            }
        }
    }

    void virtual_slots::refresh( u32 index )
    {
        for( slot& s : m_slots )
        {
            if( s.index == index )
            {
                s.dirty = true;
            }
        }
    }

    void virtual_slots::refresh_all()
    {
        for( slot& s : m_slots )
        {
            s.dirty = s.index != no_item;
        }
    }

    void virtual_slots::invalidate_positions()
    {
        for( slot& s : m_slots )
        {
            s.position = glm::dvec2( -1.0 );
        }
    }

    node virtual_slots::slot_containing( node n ) const noexcept
    {
        while( n.valid() && m_doc.alive( n ) )
        {
            const node p = m_doc.parent( n );
            if( p == m_content )
            {
                return n;
            }
            n = p;
        }
        return {};
    }

    u32 virtual_slots::index_of( node n ) const noexcept
    {
        const node s = slot_containing( n );
        for( const slot& x : m_slots )
        {
            if( x.n == s )
            {
                return x.index;
            }
        }
        return no_item;
    }

    node virtual_slots::node_of( u32 index ) const noexcept
    {
        for( const slot& s : m_slots )
        {
            if( s.index == index && index != no_item )
            {
                return s.n;
            }
        }
        return {};
    }
}
