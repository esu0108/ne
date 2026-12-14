#include "ne/ui/split_view.h"

#include "ne/ui/style_sheet.h"

#include <algorithm>
#include <utility>

namespace ne::ui
{
    namespace
    {
        const style_sheet& split_view_style()
        {
            static const builtin_style_sheet builtin_sheet( R"nss(
                .ne-split-pane { overflow: hidden; }   /* 中身が狭い区画からはみ出して隣に重ならない */
                .ne-split-bar { background: #ffffff0d; }
                .ne-split-bar:hover { background: #4c8dff66; }
                .ne-split-bar:pressed { background: #4c8dffaa; }
            )nss",
                                                      "<ui::split_view>" );
            return builtin_sheet.sheet;
        }
    }

    split_view::split_view( document& doc, interaction& input, node parent, split_view_options options, const layout_style& layout )
        : m_doc( doc ), m_input( input ), m_row( options.direction == flex_direction::row || options.direction == flex_direction::row_reverse ),
          m_bar( options.bar )
    {
        m_doc.add_style_sheet( split_view_style(), style_layer::component );
        layout_style l = layout;
        l.direction = m_row ? flex_direction::row : flex_direction::column;
        l.align_items = align::stretch;
        if( l.flex_grow == 0.0f && l.width.is_auto() && l.height.is_auto() )
        {
            l.flex_grow = 1.0f;
            l.flex_basis = length::px( 0.0f );
        }
        l.min_width = length::px( 0.0f );
        l.min_height = length::px( 0.0f );
        m_box = m_doc.create( parent, "ne-split-view", l );
        for( std::size_t i = 0; i < options.panes.size(); ++i )
        {
            if( i > 0 )
            {
                visual_style look;
                look.draggable = true;
                m_bars.push_back( m_doc.create( m_box, "ne-split-bar", layout_style{}, look ) );
                apply_bar( m_bars.back() );
            }
            layout_style p;
            p.direction = flex_direction::column;
            p.min_width = length::px( 0.0f );
            p.min_height = length::px( 0.0f );
            m_panes.push_back( { .box = m_doc.create( m_box, "ne-split-pane", p ), .options = options.panes[ i ] } );
            apply( i );
        }
    }

    split_view::~split_view() { m_doc.destroy( m_box ); }

    void split_view::apply_bar( node line )
    {
        layout_style& l = m_doc.edit_layout( line );
        l.flex_shrink = 0.0f;
        l.width = m_row ? length::px( m_bar ) : length{};
        l.height = m_row ? length{} : length::px( m_bar );
        m_doc.edit_visual( line ).cursor = m_row ? platform::cursor_shape::resize_horizontal : platform::cursor_shape::resize_vertical;
    }

    void split_view::set_direction( flex_direction direction )
    {
        const bool next = direction == flex_direction::row || direction == flex_direction::row_reverse;
        if( next == m_row )
        {
            return;
        }
        m_row = next;
        m_doc.edit_layout( m_box ).direction = m_row ? flex_direction::row : flex_direction::column;
        for( const node line : m_bars )
        {
            apply_bar( line );
        }
        for( std::size_t i = 0; i < m_panes.size(); ++i )
        {
            layout_style& l = m_doc.edit_layout( m_panes[ i ].box );
            l.width = l.height = length{};   // 前の向きの大きさを消す
            l.min_width = l.min_height = length::px( 0.0f );
            if( m_panes[ i ].options.grow && m_panes.size() > 1 )
            {
                l.flex_grow = 1.0f;   // 割合で分けていたら戻す
            }
            apply( i );
        }
    }

    void split_view::apply( std::size_t index )
    {
        const pane_entry& e = m_panes[ index ];
        layout_style& l = m_doc.edit_layout( e.box );
        length& along = m_row ? l.width : l.height;
        length& minimum = m_row ? l.min_width : l.min_height;
        minimum = length::px( e.options.min );
        if( e.options.grow )
        {
            along = length{};
            l.flex_grow = 1.0f;
            l.flex_shrink = 1.0f;
            l.flex_basis = length::px( 0.0f );
        }
        else
        {
            along = length::px( std::max( e.options.size, e.options.min ) );
            l.flex_grow = 0.0f;
            l.flex_shrink = 1.0f;   // 外が足りなければ min まで縮む
            l.flex_basis = length{};
        }
    }

    void split_view::set_size( std::size_t index, float logical )
    {
        if( index >= m_panes.size() || m_panes[ index ].options.grow )
        {
            return;
        }
        m_panes[ index ].options.size = std::max( logical, m_panes[ index ].options.min );
        apply( index );
    }

    float split_view::extent( node n ) const
    {
        const rect r = m_doc.bounds( n );
        return ( m_row ? r.width() : r.height() ) / std::max( m_doc.scale(), 0.01f );
    }

    void split_view::process()
    {
        m_changed = false;
        const float scale = std::max( m_doc.scale(), 0.01f );
        for( std::size_t i = 0; i < m_bars.size(); ++i )
        {
            if( !m_input.dragging( m_bars[ i ] ) )
            {
                continue;
            }
            const float delta = ( m_row ? m_input.drag_delta().x : m_input.drag_delta().y ) / scale;
            if( delta == 0.0f )
            {
                continue;
            }
            pane_entry& a = m_panes[ i ];
            pane_entry& b = m_panes[ i + 1 ];
            // 今の大きさで、2 つの合計を保ったまま移す(どちらも min を守る)
            const float wa = extent( a.box );
            const float wb = extent( b.box );
            const float total = wa + wb;
            const float next_a = std::clamp( wa + delta, a.options.min, std::max( total - b.options.min, a.options.min ) );
            const float next_b = total - next_a;
            if( next_a == wa )
            {
                continue;
            }
            if( !a.options.grow )
            {
                a.options.size = next_a;
                apply( i );
            }
            if( !b.options.grow )
            {
                b.options.size = next_b;
                apply( i + 1 );
            }
            if( a.options.grow && b.options.grow )
            {
                // どちらも残りを分ける: 割合で分ける
                m_doc.edit_layout( a.box ).flex_grow = next_a;
                m_doc.edit_layout( b.box ).flex_grow = next_b;
            }
            m_changed = true;
        }
    }
}
