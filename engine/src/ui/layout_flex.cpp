// display: flex の並べ方(CSS の Flexbox の一部)。
//
// 手順は CSS の Flexbox の仕様(9章)を簡単にしたもの:
//   1. 子の基準の大きさ(flex_basis → width / height → 中身の大きさ)を求め、min / max に収める
//   2. 折り返すなら、主軸の幅に収まるように行に分ける
//   3. 主軸の大きさが決まっていれば、余り(足りない分)を flex_grow(flex_shrink × 基準)の比で分ける。
//      min / max を超えた子は固定して、残りで分け直す。min が auto の子(切り抜かないもの)は中身の最小の大きさより縮めない
//   4. 交差軸の大きさ: 指定、stretch なら行の大きさ、それ以外は主軸の大きさを決めて中身から求める
//   5. justify_content と align で位置を決め、子を並べる。position::absolute の子は内側に inset で置く

#include "ui/layout_engine.h"

#include <algorithm>

namespace ne::ui
{
    document::layout_engine::flex_axes document::layout_engine::flex_axes::of( const layout_style& s, glm::vec2 inner_known, glm::vec2 inner_available,
                                                                          float scale ) noexcept
    {
        const bool is_row = s.direction == flex_direction::row || s.direction == flex_direction::row_reverse;
        const int main = is_row ? 0 : 1;
        const int cross = is_row ? 1 : 0;
        return { .style = s,
                 .row = is_row,
                 .main_reverse = s.direction == flex_direction::row_reverse || s.direction == flex_direction::column_reverse,
                 .wraps = s.wrap != flex_wrap::no_wrap,
                 .cross_reverse = s.wrap == flex_wrap::wrap_reverse,
                 .main_axis = main,
                 .cross_axis = cross,
                 .main_known = inner_known[ main ],
                 .cross_known = inner_known[ cross ],
                 .main_available = inner_available[ main ],
                 .gap_main = ( is_row ? s.gap.x : s.gap.y ) * scale,
                 .gap_cross = ( is_row ? s.gap.y : s.gap.x ) * scale,
                 .reference = inner_available };
    }

    float document::layout_engine::line_main_used( std::span<const item> line_items, float gap ) noexcept
    {
        float used = line_items.size() > 1 ? gap * static_cast<float>( line_items.size() - 1 ) : 0.0f;
        for( const item& it : line_items )
        {
            used += it.main + it.margin_main();
        }
        return used;
    }

    glm::vec2 document::layout_engine::flex( u32 index, glm::vec2 inner_known, glm::vec2 inner_available, bool arrange, float* baseline )
    {
        const flex_axes a = flex_axes::of( m_doc.m_nodes[ index ].layout, inner_known, inner_available, m_scale );
        // 作業領域は入れ子の深さごと(子を測る間に、この一覧が動かないように)
        if( m_item_pools.size() <= m_depth )
        {
            m_item_pools.resize( m_depth + 1 );
            m_line_pools.resize( m_depth + 1 );
        }
        std::vector<item>& items = m_item_pools[ m_depth ];
        std::vector<line>& lines = m_line_pools[ m_depth ];
        ++m_depth;

        collect_flex_items( index, a, items );
        break_lines( a, items, lines );
        resolve_main_sizes( a, items, lines );
        const free_space cross_free = resolve_cross_sizes( a, items, lines );

        // 中身の大きさ
        float content_main = 0.0f;
        float content_cross = 0.0f;
        for( std::size_t li = 0; li < lines.size(); ++li )
        {
            const line& l = lines[ li ];
            content_main = std::max( content_main, line_main_used( std::span( items ).subspan( l.first, l.count ), a.gap_main ) );
            content_cross += l.cross + ( li > 0 ? a.gap_cross : 0.0f );
        }
        glm::vec2 content;
        content[ a.main_axis ] = content_main;
        content[ a.cross_axis ] = content_cross;

        if( arrange || baseline )
        {
            const glm::vec2 inner( defined( inner_known.x ) ? inner_known.x : content.x, defined( inner_known.y ) ? inner_known.y : content.y );
            place_flex_items( a, items, lines, cross_free, inner );
            if( arrange )
            {
                arrange_flex_items( index, a, items, inner );
            }
            if( baseline )
            {
                *baseline = flex_baseline( a, items, lines.front() );
            }
        }

        --m_depth;
        return content;
    }

    // 1. 子の基準の大きさ(flex base size)と min / max / margin を求める
    void document::layout_engine::collect_flex_items( u32 index, const flex_axes& a, std::vector<item>& items )
    {
        const layout_style& s = a.style;
        const bool row = a.row;
        items.clear();
        for( u32 child = m_doc.m_nodes[ index ].first_child; child != no_node; child = m_doc.m_nodes[ child ].next )
        {
            const node_data& c = m_doc.m_nodes[ child ];
            if( c.layout.display == display::none || c.layout.position == position::absolute )
            {
                continue;
            }
            const layout_style& cs = c.layout;
            item it;
            it.index = child;
            // margin は物理の辺のままにするため、逆向きなら始まり・終わりを入れ替えてから求める
            const edges margin{ cs.margin.left * m_scale, cs.margin.top * m_scale, cs.margin.right * m_scale, cs.margin.bottom * m_scale };
            it.margin_main_start = row ? margin.left : margin.top;
            it.margin_main_end = row ? margin.right : margin.bottom;
            it.margin_cross_start = row ? margin.top : margin.left;
            it.margin_cross_end = row ? margin.bottom : margin.right;
            const edge_flags& automatic = cs.margin_auto;
            it.auto_main_start = row ? automatic.left : automatic.top;
            it.auto_main_end = row ? automatic.right : automatic.bottom;
            it.auto_cross_start = row ? automatic.top : automatic.left;
            it.auto_cross_end = row ? automatic.bottom : automatic.right;
            // auto の辺の値は 0(書いてあっても使わない)
            it.margin_main_start = it.auto_main_start ? 0.0f : it.margin_main_start;
            it.margin_main_end = it.auto_main_end ? 0.0f : it.margin_main_end;
            it.margin_cross_start = it.auto_cross_start ? 0.0f : it.margin_cross_start;
            it.margin_cross_end = it.auto_cross_end ? 0.0f : it.margin_cross_end;
            if( a.main_reverse )
            {
                std::swap( it.margin_main_start, it.margin_main_end );
                std::swap( it.auto_main_start, it.auto_main_end );
            }
            if( a.cross_reverse )
            {
                std::swap( it.margin_cross_start, it.margin_cross_end );
                std::swap( it.auto_cross_start, it.auto_cross_end );
            }
            const length& main_length = row ? cs.width : cs.height;
            const length& cross_length = row ? cs.height : cs.width;
            it.min_main = resolve_min( row ? cs.min_width : cs.min_height, a.reference[ a.main_axis ] );
            it.automatic_min = ( row ? cs.min_width : cs.min_height ).is_auto() && !cs.overflow.clips();
            it.max_main = resolve_max( row ? cs.max_width : cs.max_height, a.reference[ a.main_axis ] );
            it.min_cross = resolve_min( row ? cs.min_height : cs.min_width, a.reference[ a.cross_axis ] );
            it.max_cross = resolve_max( row ? cs.max_height : cs.max_width, a.reference[ a.cross_axis ] );
            it.alignment = cs.align_self == align::automatic ? s.align_items : cs.align_self;
            const float fixed_cross = resolve( cross_length, a.reference[ a.cross_axis ] );
            // 交差軸の margin が auto なら引き伸ばさない(CSS と同じ。余りを margin に分ける)
            it.stretch = it.alignment == align::stretch && !defined( fixed_cross ) && !cross_length.sized_by_content() && !it.auto_cross_start && !it.auto_cross_end;
            if( defined( fixed_cross ) )
            {
                it.cross = clamp( fixed_cross, it.min_cross, it.max_cross );
            }
            else if( it.stretch && defined( a.cross_known ) && !a.wraps )
            {
                it.cross = clamp( a.cross_known - it.margin_cross(), it.min_cross, it.max_cross );   // 1 行なら行の大きさ = 内側の大きさ
            }

            float basis = resolve( cs.flex_basis, a.reference[ a.main_axis ] );
            if( !defined( basis ) )
            {
                basis = resolve( main_length, a.reference[ a.main_axis ] );
            }
            if( !defined( basis ) )
            {
                // 中身の大きさ(交差軸が決まっていれば、その大きさで。例: 縦に並べた文字はその幅で折り返す)
                glm::vec2 known( undefined );
                known[ a.cross_axis ] = it.cross;
                glm::vec2 available = a.reference;
                available[ a.main_axis ] = a.main_available;
                basis = evaluate( child, { known, available }, false ).natural[ a.main_axis ];   // min / max の前(CSS の flex base size)
            }
            it.basis = basis;
            it.hypothetical = clamp( basis, it.min_main, it.max_main );
            items.push_back( it );
        }
    }

    // 2. 行に分ける(折り返さなければ1行)
    void document::layout_engine::break_lines( const flex_axes& a, std::span<const item> items, std::vector<line>& lines )
    {
        lines.clear();
        line current{ 0, 0, 0.0f };
        float used = 0.0f;
        for( std::size_t i = 0; i < items.size(); ++i )
        {
            const float outer = items[ i ].hypothetical + items[ i ].margin_main();
            const float with_gap = current.count == 0 ? outer : used + a.gap_main + outer;
            if( a.wraps && current.count > 0 && a.main_available != unbounded && with_gap > a.main_available )
            {
                lines.push_back( current );
                current = { i, 0, 0.0f };
                used = outer;
            }
            else
            {
                used = with_gap;
            }
            ++current.count;
        }
        if( current.count > 0 || lines.empty() )
        {
            lines.push_back( current );
        }
    }

    // 3. 主軸の大きさ(伸び縮み)
    void document::layout_engine::resolve_main_sizes( const flex_axes& a, std::span<item> items, std::span<const line> lines )
    {
        for( const line& l : lines )
        {
            const std::span<item> line_items = items.subspan( l.first, l.count );
            for( item& it : line_items )
            {
                it.main = it.hypothetical;
                it.frozen = false;
            }
            if( defined( a.main_known ) )
            {
                flex_line( a, line_items );
            }
        }
    }

    // 1 行の子を、内側の主軸の大きさに合わせて伸び縮みさせる(CSS 9.7)
    void document::layout_engine::flex_line( const flex_axes& a, std::span<item> line_items )
    {
        const float gaps = line_items.size() > 1 ? a.gap_main * static_cast<float>( line_items.size() - 1 ) : 0.0f;
        float hypothetical_total = gaps;
        for( const item& it : line_items )
        {
            hypothetical_total += it.hypothetical + it.margin_main();
        }
        const bool grow = hypothetical_total < a.main_known;
        if( !grow )
        {
            apply_automatic_min( a, line_items );
        }
        freeze_inflexible( line_items, grow );
        resolve_flexible_lengths( line_items, a.main_known - gaps, grow );
    }

    // CSS の min-width / min-height: auto: 切り抜かない要素は、中身の最小の大きさ
    // (文字なら折り返せる所ですべて折り返した大きさ)より小さく縮めない
    void document::layout_engine::apply_automatic_min( const flex_axes& a, std::span<item> line_items )
    {
        for( item& it : line_items )
        {
            if( !it.automatic_min )
            {
                continue;
            }
            glm::vec2 known( undefined );
            known[ a.cross_axis ] = it.cross;
            glm::vec2 available = a.reference;
            available[ a.main_axis ] = 0.0f;
            // aspect-ratio や max-content の要素も、比や言葉で決めた大きさではなく中身の最小まで縮められる(CSS と同じ。画像は元の大きさを保つ)
            node_data& n = m_doc.m_nodes[ it.index ];
            const length& written = a.row ? n.layout.width : n.layout.height;
            const float minimum = ( n.layout.aspect_ratio > 0.0f && !n.image ) || written.sized_by_content()
                                      ? content_minimum( n, known, available, inner_edges( n.layout, n.visual, m_scale ), a.main_axis )
                                      : evaluate( it.index, { known, available }, false ).natural[ a.main_axis ];
            it.min_main = std::max( it.min_main, std::min( { minimum, it.basis, it.max_main } ) );
            it.hypothetical = clamp( it.basis, it.min_main, it.max_main );
        }
    }

    // 伸び縮みしない子は基準の大きさのまま
    void document::layout_engine::freeze_inflexible( std::span<item> line_items, bool grow ) const
    {
        for( item& it : line_items )
        {
            const layout_style& cs = m_doc.m_nodes[ it.index ].layout;
            const float factor = grow ? cs.flex_grow : cs.flex_shrink;
            if( factor <= 0.0f || ( grow ? it.basis > it.hypothetical : it.basis < it.hypothetical ) )
            {
                it.frozen = true;
            }
        }
    }

    // 余り(足りない分)を重みで分け、min / max に当たった子を固定して分け直す
    void document::layout_engine::resolve_flexible_lengths( std::span<item> line_items, float line_space, bool grow ) const
    {
        // 伸びる量の重み(縮むときは基準の大きさを掛ける)
        const auto factor_of = [ & ]( const item& it )
        {
            const layout_style& cs = m_doc.m_nodes[ it.index ].layout;
            return grow ? cs.flex_grow : cs.flex_shrink * it.basis;
        };
        for( std::size_t round = 0; round <= line_items.size(); ++round )
        {
            float space = line_space;
            float factors = 0.0f;
            for( const item& it : line_items )
            {
                space -= it.margin_main() + ( it.frozen ? it.main : it.basis );
                if( !it.frozen )
                {
                    factors += factor_of( it );
                }
            }
            if( factors <= 0.0f )
            {
                break;
            }
            float violation = 0.0f;
            for( item& it : line_items )
            {
                if( it.frozen )
                {
                    continue;
                }
                const float target = it.basis + space * factor_of( it ) / factors;
                it.main = clamp( target, it.min_main, it.max_main );
                violation += it.main - target;
            }
            bool changed = false;
            for( item& it : line_items )
            {
                if( it.frozen )
                {
                    continue;
                }
                const bool at_min = it.main <= it.min_main && it.min_main > 0.0f;
                const bool at_max = it.main >= it.max_main;
                if( violation == 0.0f || ( violation > 0.0f && at_min ) || ( violation < 0.0f && at_max ) )
                {
                    it.frozen = true;
                    changed = true;
                }
            }
            if( violation == 0.0f || !changed )
            {
                break;
            }
        }
    }

    // 4. 交差軸の大きさ。1 行(折り返さない)なら行の大きさ = 内側の大きさ。折り返すなら余りを align_content で配る
    document::layout_engine::free_space document::layout_engine::resolve_cross_sizes( const flex_axes& a, std::span<item> items, std::span<line> lines )
    {
        for( line& l : lines )
        {
            l.cross = 0.0f;
            l.baseline = undefined;
            float below = 0.0f;   // 揃えたベースラインから、それを共有する子の終わりの辺までの一番大きい距離
            for( item& it : items.subspan( l.first, l.count ) )
            {
                if( !defined( it.cross ) )
                {
                    glm::vec2 known( undefined );
                    known[ a.main_axis ] = it.main;
                    glm::vec2 available = a.reference;
                    available[ a.main_axis ] = it.main;
                    it.cross = clamp( compute( it.index, { known, available }, false )[ a.cross_axis ], it.min_cross, it.max_cross );
                }
                l.cross = std::max( l.cross, it.cross + it.margin_cross() );
                if( it.aligns_baseline( a.row ) )
                {
                    const float from_top = baseline_or_bottom( it.index, a.size_of( it.main, it.cross ) );
                    it.baseline = a.cross_reverse ? it.cross - from_top : from_top;
                    const float above = it.margin_cross_start + it.baseline;
                    l.baseline = defined( l.baseline ) ? std::max( l.baseline, above ) : above;
                    below = std::max( below, it.cross - it.baseline + it.margin_cross_end );
                }
            }
            if( defined( l.baseline ) )
            {
                l.cross = std::max( l.cross, l.baseline + below );
            }
        }
        free_space distribution;
        if( !a.wraps && defined( a.cross_known ) )
        {
            lines[ 0 ].cross = a.cross_known;
        }
        else if( a.wraps && defined( a.cross_known ) )
        {
            float used = lines.size() > 1 ? a.gap_cross * static_cast<float>( lines.size() - 1 ) : 0.0f;
            for( const line& l : lines )
            {
                used += l.cross;
            }
            const float free = a.cross_known - used;
            const justify j = a.style.align_content;
            if( j == justify::normal || j == justify::stretch )
            {
                if( free > 0.0f )
                {
                    for( line& l : lines )
                    {
                        l.cross += free / static_cast<float>( lines.size() );
                    }
                }
            }
            else
            {
                distribution = distribute_free_space( j, free, lines.size() );
            }
        }
        for( const line& l : lines )
        {
            for( item& it : items.subspan( l.first, l.count ) )
            {
                if( it.stretch )
                {
                    it.cross = clamp( l.cross - it.margin_cross(), it.min_cross, it.max_cross );
                }
            }
        }
        return distribution;
    }

    // 5. 子の位置を決める(大きさは決まっている)
    void document::layout_engine::place_flex_items( const flex_axes& a, std::span<item> items, std::span<const line> lines, const free_space& cross_free,
                                                  glm::vec2 inner ) const
    {
        const int main_axis = a.main_axis;
        const int cross_axis = a.cross_axis;
        float cursor_cross = cross_free.lead;
        for( const line& l : lines )
        {
            const std::span<item> line_items = items.subspan( l.first, l.count );
            const float free = inner[ main_axis ] - line_main_used( line_items, a.gap_main );
            // 主軸の margin: auto があれば、余りを等しく分ける(justify_content は効かない。余りが無ければ 0)
            u32 auto_margins = 0;
            for( const item& it : line_items )
            {
                auto_margins += ( it.auto_main_start ? 1u : 0u ) + ( it.auto_main_end ? 1u : 0u );
            }
            const float auto_margin = auto_margins > 0 && free > 0.0f ? free / static_cast<float>( auto_margins ) : 0.0f;
            const free_space main_free = distribute_free_space( auto_margins > 0 ? justify::start : a.style.justify_content, free, l.count );

            float cursor_main = main_free.lead;
            for( item& it : line_items )
            {
                const float room = l.cross - it.cross - it.margin_cross();
                float offset_cross = it.margin_cross_start;
                if( ( it.auto_cross_start || it.auto_cross_end ) && room > 0.0f )
                {
                    // 交差軸の margin: auto に余りを分ける(両方なら真ん中。align_self は効かない)
                    offset_cross += it.auto_cross_start ? ( it.auto_cross_end ? room * 0.5f : room ) : 0.0f;
                }
                else if( it.alignment == align::center )
                {
                    offset_cross += room * 0.5f;
                }
                else if( it.alignment == align::end )
                {
                    offset_cross += room;
                }
                else if( it.aligns_baseline( a.row ) )
                {
                    offset_cross = l.baseline - it.baseline;
                }
                if( it.auto_main_start )
                {
                    cursor_main += auto_margin;
                }
                it.position[ main_axis ] = cursor_main + it.margin_main_start;
                it.position[ cross_axis ] = cursor_cross + offset_cross;
                // 逆向き: 論理の位置で求めてから、内側の大きさの中で裏返す
                if( a.main_reverse )
                {
                    it.position[ main_axis ] = inner[ main_axis ] - it.position[ main_axis ] - it.main;
                }
                if( a.cross_reverse )
                {
                    it.position[ cross_axis ] = inner[ cross_axis ] - it.position[ cross_axis ] - it.cross;
                }
                cursor_main += it.margin_main_start + it.main + it.margin_main_end + a.gap_main + main_free.between + ( it.auto_main_end ? auto_margin : 0.0f );
            }
            cursor_cross += l.cross + a.gap_cross + cross_free.between;
        }
    }

    // 6. 決めた位置に子を並べる
    void document::layout_engine::arrange_flex_items( u32 index, const flex_axes& a, std::span<const item> items, glm::vec2 inner )
    {
        node_data& n = m_doc.m_nodes[ index ];
        const edges inset = inner_edges( a.style, n.visual, m_scale );
        const glm::vec2 origin( inset.left, inset.top );
        glm::vec2 extent( 0.0f );
        for( const item& it : items )
        {
            const glm::vec2 child_size = a.size_of( it.main, it.cross );
            compute( it.index, { child_size, a.reference }, true );
            node_data& c = m_doc.m_nodes[ it.index ];
            c.position = origin + it.position + relative_offset( c.layout, inner );   // relative は並べた位置からずらす(並びは変えない)
            extent = glm::max( extent, c.position + child_size );
            if( !c.layout.overflow.clips() )
            {
                extent = glm::max( extent, c.position + c.content_extent );   // 子からはみ出した中身も(CSS と同じ)
            }
        }

        place_absolute( index, extent );
        m_doc.m_nodes[ index ].content_extent = extent + glm::vec2( inset.right, inset.bottom );
    }

    // コンテナのベースライン(CSS と同じ): 最初の行にベースラインで揃えた子があればその位置、無ければ最初の子のもの
    float document::layout_engine::flex_baseline( const flex_axes& a, std::span<const item> items, const line& first_line )
    {
        const std::span<const item> line_items = items.subspan( first_line.first, first_line.count );
        if( line_items.empty() )
        {
            return undefined;
        }
        const auto aligned = std::ranges::find_if( line_items, [ & ]( const item& it ) { return it.aligns_baseline( a.row ); } );
        const item& it = aligned != line_items.end() ? *aligned : line_items.front();
        return it.position.y + baseline_or_bottom( it.index, a.size_of( it.main, it.cross ) );
    }
}
