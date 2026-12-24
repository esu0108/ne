// display: grid の並べ方。CSS Grid の一部を簡単にした手順:
//   1. 明示のトラック(auto-fill / auto-fit の繰り返しは内側の大きさから数を決める)
//   2. 置き方: 列も行も決まった要素 → 行の流れなら行だけ決まった要素(その行の空いている所)→ 残りを順に(カーソルから空いている所)
//   3. トラックの数(明示と置いた要素の大きい方)。明示の外は grid_auto_* を順に繰り返す。auto-fit の空の繰り返しは 0
//   4. 列、次に行(列の幅で中身を測る)の大きさ: 決まった大きさ → 中身(min / max-content。またがる要素の足りない分は
//      またいだトラックに等しく足す)→ 余りを上限まで → fr を比で(中身より小さくしない)→ 余りを auto のトラックに(stretch)
//   5. justify_content / align_content でトラックを置き、要素をセルの中に justify / align で置く

#include "ui/layout_engine.h"

#include <algorithm>

namespace ne::ui
{
    namespace
    {
        bool is_intrinsic( const grid_size& g ) noexcept
        {
            return g.kind == grid_size::unit::automatic || g.kind == grid_size::unit::min_content || g.kind == grid_size::unit::max_content;
        }
        bool is_flexible( const grid_size& max ) noexcept
        {
            return max.kind == grid_size::unit::fraction;
        }
    }

    float document::layout_engine::track_size( const grid_size& g, float reference ) const noexcept
    {
        switch( g.kind )
        {
        case grid_size::unit::pixels: return g.value * m_scale;
        case grid_size::unit::percent: return defined( reference ) && reference != unbounded ? reference * g.value * 0.01f : undefined;
        default: return undefined;
        }
    }

    // auto-fill / auto-fit の繰り返しの数(内側の大きさ space に入るだけ。少なくとも 1)
    std::size_t document::layout_engine::repetitions( const grid_template& t, float space, float gap, float reference ) const noexcept
    {
        if( !defined( space ) || space == unbounded )
        {
            return 1;
        }
        const std::span<const grid_track> tracks = t.tracks();
        const std::size_t first = t.repeat_first();
        const std::size_t count = t.repeat_count();
        // 決まった大きさ(最大が決まっていればそれ、無ければ最小)
        const auto fixed = [ & ]( const grid_track& track ) {
            const float mx = track_size( track.max, reference );
            const float mn = track_size( track.min, reference );
            return defined( mx ) ? mx : defined( mn ) ? mn : 0.0f;
        };
        float others = 0.0f;
        float group = 0.0f;
        for( std::size_t i = 0; i < tracks.size(); ++i )
        {
            ( i >= first && i < first + count ? group : others ) += fixed( tracks[ i ] );
        }
        const float per = group + gap * static_cast<float>( count );
        if( per <= 0.0f )
        {
            return 1;
        }
        const float others_count = static_cast<float>( tracks.size() - count );
        const float room = space - others - gap * ( others_count - 1.0f );
        return static_cast<std::size_t>( std::clamp( std::floor( room / per ), 1.0f, 10000.0f ) );
    }

    document::layout_engine::repeat_range document::layout_engine::expand_tracks( const grid_template& t, float space, float gap, float reference,
                                                                                  std::vector<grid_track_state>& out )
    {
        out.clear();
        const std::span<const grid_track> tracks = t.tracks();
        const auto push = [ & ]( const grid_track& track ) {
            grid_track_state st;
            st.min = track.min;
            st.max = track.max;
            // 割合の基準が決まっていなければ auto
            if( st.min.kind == grid_size::unit::percent && !defined( track_size( st.min, reference ) ) )
            {
                st.min = grid_size::automatic();
            }
            if( st.max.kind == grid_size::unit::percent && !defined( track_size( st.max, reference ) ) )
            {
                st.max = grid_size::automatic();
            }
            out.push_back( st );
        };
        if( t.repeat() == grid_repeat::none )
        {
            for( const grid_track& track : tracks )
            {
                push( track );
            }
            return {};
        }
        const std::size_t first = t.repeat_first();
        const std::size_t count = t.repeat_count();
        for( std::size_t i = 0; i < first; ++i )
        {
            push( tracks[ i ] );
        }
        repeat_range range{ .begin = out.size() };
        for( std::size_t r = repetitions( t, space, gap, reference ); r > 0; --r )
        {
            for( std::size_t i = first; i < first + count; ++i )
            {
                push( tracks[ i ] );
            }
        }
        range.end = out.size();
        for( std::size_t i = first + count; i < tracks.size(); ++i )
        {
            push( tracks[ i ] );
        }
        return range;
    }

    // 要素の、セルの中での大きさ(axis 0: 幅、1: 高さ。高さは幅 other が決まってから)
    float document::layout_engine::grid_item_size( const grid_item& it, int axis, float cell, float other )
    {
        const layout_style& cs = m_doc.m_nodes[ it.index ].layout;
        const float margins = it.margin_start[ axis ] + it.margin_end[ axis ];
        const float room = std::max( cell - margins, 0.0f );
        const float lo = resolve_min( axis == 0 ? cs.min_width : cs.min_height, cell );
        const float hi = resolve_max( axis == 0 ? cs.max_width : cs.max_height, cell );
        const length& written = axis == 0 ? cs.width : cs.height;
        const float fixed = resolve( written, cell );
        if( defined( fixed ) )
        {
            return clamp( fixed, lo, hi );
        }
        // aspect-ratio の要素は、幅をセルに合わせて高さを比で決める(高さが px で決まっていれば、幅を比で決める)
        const bool from_ratio = cs.aspect_ratio > 0.0f && ( axis == 1 || cs.height.kind == length::unit::pixels );
        if( it.alignment[ axis ] == align::stretch && !written.sized_by_content() && !from_ratio && !it.auto_start[ axis ] && !it.auto_end[ axis ] )
        {
            return clamp( room, lo, hi );
        }
        if( axis == 0 )
        {
            return compute( it.index, { glm::vec2( undefined ), glm::vec2( room, undefined ) }, false ).x;
        }
        return compute( it.index, { glm::vec2( other, undefined ), glm::vec2( other, room ) }, false ).y;
    }

    // 見えるトラック(auto-fit で畳んだものを除く)の間の隙間の和
    float document::layout_engine::track_gaps( std::span<const grid_track_state> tracks, std::size_t first, std::size_t count, float gap ) noexcept
    {
        std::size_t shown = 0;
        for( const grid_track_state& t : tracks.subspan( first, count ) )
        {
            shown += t.collapsed ? 0 : 1;
        }
        return shown > 1 ? gap * static_cast<float>( shown - 1 ) : 0.0f;
    }

    float document::layout_engine::tracks_total( std::span<const grid_track_state> tracks, float gap ) noexcept
    {
        float sum = track_gaps( tracks, 0, tracks.size(), gap );
        for( const grid_track_state& t : tracks )
        {
            sum += t.base;
        }
        return sum;
    }

    // トラックの大きさ。決まった大きさ → 中身 → 余りを上限まで → fr → 余りを auto に
    void document::layout_engine::size_tracks( std::vector<grid_track_state>& tracks, std::span<grid_item> items, int axis, float space, float gap,
                                             justify distribution )
    {
        for( grid_track_state& t : tracks )
        {
            const float mn = track_size( t.min, space );
            const float mx = track_size( t.max, space );
            t.base = defined( mn ) ? mn : 0.0f;
            t.limit = defined( mx ) ? std::max( mx, t.base ) : -1.0f;   // -1: まだ決まっていない(中身で決める)
        }
        fit_tracks_to_items( tracks, items, axis, gap );
        const bool bounded = defined( space ) && space != unbounded;
        if( bounded )
        {
            grow_tracks_to_limits( tracks, space, gap );
        }
        else
        {
            for( grid_track_state& t : tracks )
            {
                if( !is_flexible( t.max ) )
                {
                    t.base = t.limit;   // 大きさが決まっていなければ上限まで広げる
                }
            }
        }

        bool any_flexible = false;
        for( const grid_track_state& t : tracks )
        {
            any_flexible = any_flexible || ( is_flexible( t.max ) && !t.collapsed );
        }
        if( any_flexible )
        {
            expand_flexible_tracks( tracks, items, axis, space, gap );
        }
        else if( bounded && ( distribution == justify::normal || distribution == justify::stretch ) )
        {
            // 余りを auto のトラックに等しく(CSS の stretch)
            const float free = space - tracks_total( tracks, gap );
            std::size_t autos = 0;
            for( const grid_track_state& t : tracks )
            {
                autos += !t.collapsed && t.max.kind == grid_size::unit::automatic ? 1 : 0;
            }
            if( free > 0.0f && autos > 0 )
            {
                for( grid_track_state& t : tracks )
                {
                    if( !t.collapsed && t.max.kind == grid_size::unit::automatic )
                    {
                        t.base += free / static_cast<float>( autos );
                    }
                }
            }
        }
    }

    // 中身の大きさ(min / max-content)でトラックの大きさと上限を決める
    void document::layout_engine::fit_tracks_to_items( std::vector<grid_track_state>& tracks, std::span<const grid_item> items, int axis, float gap )
    {
        // 1 本だけのトラックにある要素から、次にいくつものトラックにまたがる要素
        for( const grid_item& it : items )
        {
            if( it.span[ axis ] == 1 )
            {
                fit_single_track_item( tracks, it, axis );
            }
        }
        for( const grid_item& it : items )
        {
            if( it.span[ axis ] >= 2 )
            {
                fit_spanning_item( tracks, it, axis, gap );
            }
        }
        for( grid_track_state& t : tracks )
        {
            if( t.collapsed )
            {
                t.base = t.limit = 0.0f;
                continue;
            }
            t.limit = t.limit < 0.0f ? t.base : std::max( t.limit, t.base );
        }
    }

    void document::layout_engine::fit_single_track_item( std::vector<grid_track_state>& tracks, const grid_item& it, int axis ) noexcept
    {
        grid_track_state& t = tracks[ static_cast<std::size_t>( it.start[ axis ] ) ];
        if( t.collapsed )
        {
            return;
        }
        if( is_intrinsic( t.min ) )
        {
            t.base = std::max( t.base, t.min.kind == grid_size::unit::max_content ? it.max_contribution[ axis ] : it.min_contribution[ axis ] );
        }
        if( t.max.kind == grid_size::unit::automatic || t.max.kind == grid_size::unit::max_content )
        {
            t.limit = std::max( t.limit, it.max_contribution[ axis ] );
        }
        else if( t.max.kind == grid_size::unit::min_content )
        {
            t.limit = std::max( t.limit, it.min_contribution[ axis ] );
        }
    }

    // いくつものトラックにまたがる要素: 足りない分を、またいだ中身で決まるトラックに等しく足す
    void document::layout_engine::fit_spanning_item( std::vector<grid_track_state>& tracks, const grid_item& it, int axis, float gap ) noexcept
    {
        const std::size_t first = static_cast<std::size_t>( it.start[ axis ] );
        const std::size_t count = static_cast<std::size_t>( it.span[ axis ] );
        const std::span<grid_track_state> spanned = std::span( tracks ).subspan( first, count );
        bool has_flexible = false;
        float base_total = track_gaps( tracks, first, count, gap );
        float limit_total = base_total;
        std::size_t intrinsic_min = 0;
        std::size_t intrinsic_max = 0;
        for( const grid_track_state& t : spanned )
        {
            has_flexible = has_flexible || is_flexible( t.max );
            base_total += t.base;
            limit_total += t.limit < 0.0f ? t.base : t.limit;
            intrinsic_min += !t.collapsed && is_intrinsic( t.min ) ? 1 : 0;
            intrinsic_max += !t.collapsed && !is_flexible( t.max ) && is_intrinsic( t.max ) ? 1 : 0;
        }
        const float extra_base = it.min_contribution[ axis ] - base_total;
        if( extra_base > 0.0f && intrinsic_min > 0 )
        {
            for( grid_track_state& t : spanned )
            {
                if( !t.collapsed && is_intrinsic( t.min ) && ( !has_flexible || is_flexible( t.max ) ) )
                {
                    t.base += extra_base / static_cast<float>( intrinsic_min );
                }
            }
        }
        const float extra_limit = it.max_contribution[ axis ] - limit_total;
        if( !has_flexible && extra_limit > 0.0f && intrinsic_max > 0 )
        {
            for( grid_track_state& t : spanned )
            {
                if( !t.collapsed && !is_flexible( t.max ) && is_intrinsic( t.max ) )
                {
                    t.limit = ( t.limit < 0.0f ? t.base : t.limit ) + extra_limit / static_cast<float>( intrinsic_max );
                }
            }
        }
    }

    // 余りを、fr でないトラックに上限まで等しく
    void document::layout_engine::grow_tracks_to_limits( std::vector<grid_track_state>& tracks, float space, float gap )
    {
        const auto growable = []( const grid_track_state& t ) { return !t.collapsed && !is_flexible( t.max ) && t.base < t.limit; };
        for( int round = 0; round < 8; ++round )
        {
            const float free = space - tracks_total( tracks, gap );
            std::size_t count = 0;
            for( const grid_track_state& t : tracks )
            {
                count += growable( t ) ? 1 : 0;
            }
            if( free <= 0.0f || count == 0 )
            {
                break;
            }
            const float share = free / static_cast<float>( count );
            for( grid_track_state& t : tracks )
            {
                if( growable( t ) )
                {
                    t.base = std::min( t.base + share, t.limit );
                }
            }
        }
    }

    // fr: 残りを比で分ける。比の分より中身が大きいトラックは fr でないとみなして分け直す
    void document::layout_engine::expand_flexible_tracks( std::vector<grid_track_state>& tracks, std::span<const grid_item> items, int axis, float space,
                                                        float gap )
    {
        const auto flexible = []( const grid_track_state& t ) { return is_flexible( t.max ) && !t.collapsed; };
        float fr = 0.0f;
        if( defined( space ) && space != unbounded )
        {
            std::vector<u8>& fixed = m_fixed_fr_tracks;
            fixed.assign( tracks.size(), 0 );
            const float gaps = track_gaps( tracks, 0, tracks.size(), gap );
            for( int round = 0; round <= static_cast<int>( tracks.size() ); ++round )
            {
                float leftover = space - gaps;
                float factors = 0.0f;
                for( std::size_t i = 0; i < tracks.size(); ++i )
                {
                    const grid_track_state& t = tracks[ i ];
                    if( flexible( t ) && !fixed[ i ] )
                    {
                        factors += t.max.value;
                    }
                    else
                    {
                        leftover -= t.base;
                    }
                }
                fr = std::max( leftover, 0.0f ) / std::max( factors, 1.0f );   // 比の合計が 1 より小さければ残りの一部だけ(CSS と同じ)
                bool changed = false;
                for( std::size_t i = 0; i < tracks.size(); ++i )
                {
                    const grid_track_state& t = tracks[ i ];
                    if( flexible( t ) && !fixed[ i ] && t.base > t.max.value * fr )
                    {
                        fixed[ i ] = 1;
                        changed = true;
                    }
                }
                if( !changed )
                {
                    break;
                }
            }
            for( std::size_t i = 0; i < tracks.size(); ++i )
            {
                grid_track_state& t = tracks[ i ];
                if( flexible( t ) && !fixed[ i ] )
                {
                    t.base = std::max( t.base, t.max.value * fr );
                }
            }
            return;
        }
        // 大きさが決まっていない: 1fr = 中身の大きさ ÷ 比 の一番大きいもの
        for( const grid_track_state& t : tracks )
        {
            if( flexible( t ) && t.max.value > 0.0f )
            {
                fr = std::max( fr, t.base / std::max( t.max.value, 1.0f ) );
            }
        }
        for( const grid_item& it : items )
        {
            const grid_track_state& t = tracks[ static_cast<std::size_t>( it.start[ axis ] ) ];
            if( it.span[ axis ] == 1 && flexible( t ) && t.max.value > 0.0f )
            {
                fr = std::max( fr, it.max_contribution[ axis ] / std::max( t.max.value, 1.0f ) );
            }
        }
        for( grid_track_state& t : tracks )
        {
            if( flexible( t ) )
            {
                t.base = std::max( t.base, t.max.value * fr );
            }
        }
    }

    // トラックの位置(justify_content / align_content で余りを配る)。中身の大きさ(トラックと隙間の和)を返す
    float document::layout_engine::place_tracks( std::vector<grid_track_state>& tracks, float space, float gap, justify distribution )
    {
        float content = 0.0f;
        std::size_t shown = 0;
        for( const grid_track_state& t : tracks )
        {
            if( !t.collapsed )
            {
                content += t.base + ( shown > 0 ? gap : 0.0f );
                ++shown;
            }
        }
        const float free = defined( space ) && space != unbounded ? space - content : 0.0f;
        const free_space f = distribute_free_space( distribution, free, shown );
        float cursor = f.lead;
        bool first = true;
        for( grid_track_state& t : tracks )
        {
            if( t.collapsed )
            {
                t.position = cursor;
                continue;
            }
            if( !first )
            {
                cursor += gap + f.between;
            }
            t.position = cursor;
            cursor += t.base;
            first = false;
        }
        return content;
    }

    glm::vec2 document::layout_engine::grid( u32 index, glm::vec2 inner_known, glm::vec2 inner_available, bool arrange, float* baseline )
    {
        if( m_grid_pools.size() <= m_depth )
        {
            m_grid_pools.resize( m_depth + 1 );
        }
        grid_work& w = m_grid_pools[ m_depth ];
        ++m_depth;
        const layout_style& s = m_doc.m_nodes[ index ].layout;
        const glm::vec2 gap = s.gap * m_scale;

        // 1. 明示のトラック
        for( int a = 0; a < 2; ++a )
        {
            const float space = defined( inner_known[ a ] ) ? inner_known[ a ] : inner_available[ a ];
            const repeat_range repeated = expand_tracks( a == 0 ? s.grid_columns : s.grid_rows, space, gap[ a ], inner_known[ a ], w.tracks[ a ] );
            w.repeat_begin[ a ] = repeated.begin;
            w.repeat_end[ a ] = repeated.end;
            w.explicit_count[ a ] = w.tracks[ a ].size();
        }
        // 2. 要素と置き方
        collect_grid_items( index, w );
        const int minor = s.grid_auto_flow == grid_flow::row ? 0 : 1;
        const int minor_count = auto_place_grid_items( w, minor );
        // 3. トラックの数と、明示の外のトラック
        add_implicit_tracks( s, w, minor, minor_count );

        // 4. 列の大きさ(中身の幅: min-content は使える幅 0、max-content は制限なしで測る)
        const glm::vec2 reference = inner_available;
        for( grid_item& it : w.items )
        {
            const float margins = it.margin_start[ 0 ] + it.margin_end[ 0 ];
            it.min_contribution[ 0 ] = compute( it.index, { glm::vec2( undefined ), glm::vec2( 0.0f, reference.y ) }, false ).x + margins;
            it.max_contribution[ 0 ] = compute( it.index, { glm::vec2( undefined ), glm::vec2( unbounded, reference.y ) }, false ).x + margins;
        }
        size_tracks( w.tracks[ 0 ], w.items, 0, inner_known.x, gap.x, s.justify_content );
        const float content_x = place_tracks( w.tracks[ 0 ], inner_known.x, gap.x, s.justify_content );
        // 行の大きさ(列の幅で並べたときの高さ)
        for( grid_item& it : w.items )
        {
            const float width = grid_item_size( it, 0, grid_area( w.tracks[ 0 ], it, 0 ).y, undefined );
            it.size.x = width;
            const float margins = it.margin_start[ 1 ] + it.margin_end[ 1 ];
            const float height = compute( it.index, { glm::vec2( width, undefined ), glm::vec2( width, reference.y ) }, false ).y + margins;
            it.min_contribution[ 1 ] = height;
            it.max_contribution[ 1 ] = height;
        }
        size_tracks( w.tracks[ 1 ], w.items, 1, inner_known.y, gap.y, s.align_content );
        const float content_y = place_tracks( w.tracks[ 1 ], inner_known.y, gap.y, s.align_content );

        const glm::vec2 content( content_x, content_y );
        if( arrange )
        {
            arrange_grid_items( index, w, content );
        }
        if( baseline )
        {
            *baseline = grid_baseline( w );
        }

        --m_depth;
        return content;
    }

    // 要素の格納先(線の番号)・margin・揃え方
    void document::layout_engine::collect_grid_items( u32 index, grid_work& w )
    {
        const layout_style& s = m_doc.m_nodes[ index ].layout;
        w.items.clear();
        for( u32 child = m_doc.m_nodes[ index ].first_child; child != no_node; child = m_doc.m_nodes[ child ].next )
        {
            const node_data& c = m_doc.m_nodes[ child ];
            if( c.layout.display == display::none || c.layout.position == position::absolute )
            {
                continue;
            }
            const layout_style& cs = c.layout;
            grid_item it;
            it.index = child;
            for( int a = 0; a < 2; ++a )
            {
                const grid_placement& p = a == 0 ? cs.grid_column : cs.grid_row;
                const int lines = static_cast<int>( w.explicit_count[ a ] ) + 1;
                const auto to_index = [ & ]( i16 l ) { return l > 0 ? l - 1 : std::max( 0, lines + l ); };   // 線の番号 → 0 からの番号
                int span = std::max<int>( p.span, 1 );
                int start = -1;
                if( p.start != 0 && p.end != 0 )
                {
                    int first = to_index( p.start );
                    int last = to_index( p.end );
                    if( last < first )
                    {
                        std::swap( first, last );
                    }
                    start = first;
                    span = std::max( last - first, 1 );
                }
                else if( p.start != 0 )
                {
                    start = to_index( p.start );
                }
                else if( p.end != 0 )
                {
                    start = std::max( to_index( p.end ) - span, 0 );
                }
                it.start[ a ] = start;
                it.span[ a ] = span;
            }
            it.margin_start[ 0 ] = cs.margin_auto.left ? 0.0f : cs.margin.left * m_scale;
            it.margin_end[ 0 ] = cs.margin_auto.right ? 0.0f : cs.margin.right * m_scale;
            it.margin_start[ 1 ] = cs.margin_auto.top ? 0.0f : cs.margin.top * m_scale;
            it.margin_end[ 1 ] = cs.margin_auto.bottom ? 0.0f : cs.margin.bottom * m_scale;
            it.auto_start[ 0 ] = cs.margin_auto.left;
            it.auto_end[ 0 ] = cs.margin_auto.right;
            it.auto_start[ 1 ] = cs.margin_auto.top;
            it.auto_end[ 1 ] = cs.margin_auto.bottom;
            it.alignment[ 0 ] = cs.justify_self == align::automatic ? s.justify_items : cs.justify_self;
            it.alignment[ 1 ] = cs.align_self == align::automatic ? s.align_items : cs.align_self;
            w.items.push_back( it );
        }
    }

    // セルの埋まり具合(major 行 × minor 列。行の流れなら minor = 列)
    bool document::layout_engine::grid_occupancy::taken( int mj, int mn ) const noexcept
    {
        return mj < major_count && cells[ static_cast<std::size_t>( mj * minor_count + mn ) ] != 0;
    }

    bool document::layout_engine::grid_occupancy::fits( const grid_item& it, int mj, int mn ) const noexcept
    {
        if( mn + it.span[ minor ] > minor_count )
        {
            return false;
        }
        for( int y = mj; y < mj + it.span[ major ]; ++y )
        {
            for( int x = mn; x < mn + it.span[ minor ]; ++x )
            {
                if( taken( y, x ) )
                {
                    return false;
                }
            }
        }
        return true;
    }

    void document::layout_engine::grid_occupancy::place( grid_item& it, int mj, int mn )
    {
        it.start[ major ] = mj;
        it.start[ minor ] = mn;
        const int end = mj + it.span[ major ];
        if( end > major_count )
        {
            cells.resize( static_cast<std::size_t>( end * minor_count ), 0 );
            major_count = end;
        }
        for( int y = mj; y < end; ++y )
        {
            for( int x = mn; x < std::min( mn + it.span[ minor ], minor_count ); ++x )
            {
                cells[ static_cast<std::size_t>( y * minor_count + x ) ] = 1;
            }
        }
    }

    // 自動で置く: 列も行も決まった要素 → major だけ決まった要素 → 残りを順に。minor の数を返す
    int document::layout_engine::auto_place_grid_items( grid_work& w, int minor )
    {
        const int major = 1 - minor;
        int minor_count = static_cast<int>( w.explicit_count[ minor ] );
        for( const grid_item& it : w.items )
        {
            minor_count = std::max( minor_count, it.start[ minor ] >= 0 ? it.start[ minor ] + it.span[ minor ] : it.span[ minor ] );
        }
        minor_count = std::max( minor_count, 1 );
        w.occupied.clear();
        grid_occupancy occupancy{ w.occupied, minor, major, minor_count };

        for( grid_item& it : w.items )   // 両方決まっている
        {
            if( it.start[ 0 ] >= 0 && it.start[ 1 ] >= 0 )
            {
                occupancy.place( it, it.start[ major ], it.start[ minor ] );
            }
        }
        for( grid_item& it : w.items )   // major だけ決まっている: その行(列)の空いている所
        {
            if( it.start[ major ] >= 0 && it.start[ minor ] < 0 )
            {
                int mn = 0;
                while( mn + it.span[ minor ] <= minor_count && !occupancy.fits( it, it.start[ major ], mn ) )
                {
                    ++mn;
                }
                occupancy.place( it, it.start[ major ], mn + it.span[ minor ] <= minor_count ? mn : 0 );
            }
        }
        int cursor_major = 0;
        int cursor_minor = 0;
        for( grid_item& it : w.items )
        {
            if( it.start[ major ] >= 0 )
            {
                continue;
            }
            if( it.start[ minor ] >= 0 )
            {
                // minor だけ決まっている: カーソルより前なら次の行(列)へ
                if( it.start[ minor ] < cursor_minor )
                {
                    ++cursor_major;
                }
                cursor_minor = it.start[ minor ];
                while( !occupancy.fits( it, cursor_major, cursor_minor ) )
                {
                    ++cursor_major;
                }
                occupancy.place( it, cursor_major, cursor_minor );
                continue;
            }
            for( ;; )
            {
                if( cursor_minor + it.span[ minor ] > minor_count )
                {
                    ++cursor_major;
                    cursor_minor = 0;
                }
                if( occupancy.fits( it, cursor_major, cursor_minor ) )
                {
                    occupancy.place( it, cursor_major, cursor_minor );
                    cursor_minor += it.span[ minor ];
                    break;
                }
                ++cursor_minor;
            }
        }
        return minor_count;
    }

    // トラックの数(明示と置いた要素の大きい方)。明示の外は grid_auto_* を順に繰り返す。auto-fit の空の繰り返しは 0
    void document::layout_engine::add_implicit_tracks( const layout_style& s, grid_work& w, int minor, int minor_count )
    {
        for( int a = 0; a < 2; ++a )
        {
            std::size_t count = w.explicit_count[ a ];
            for( const grid_item& it : w.items )
            {
                count = std::max( count, static_cast<std::size_t>( it.start[ a ] + it.span[ a ] ) );
            }
            if( a == minor )
            {
                count = std::max( count, static_cast<std::size_t>( minor_count ) );
            }
            const std::span<const grid_track> autos = ( a == 0 ? s.grid_auto_columns : s.grid_auto_rows ).tracks();
            for( std::size_t i = w.explicit_count[ a ]; i < count; ++i )
            {
                const grid_track track = autos.empty() ? grid_track{} : autos[ ( i - w.explicit_count[ a ] ) % autos.size() ];
                grid_track_state st;
                st.min = track.min;
                st.max = track.max;
                w.tracks[ a ].push_back( st );
            }
            if( ( a == 0 ? s.grid_columns : s.grid_rows ).repeat() == grid_repeat::fit )
            {
                for( std::size_t i = w.repeat_begin[ a ]; i < w.repeat_end[ a ]; ++i )
                {
                    bool used = false;
                    for( const grid_item& it : w.items )
                    {
                        used = used || ( static_cast<std::size_t>( it.start[ a ] ) <= i && i < static_cast<std::size_t>( it.start[ a ] + it.span[ a ] ) );
                    }
                    w.tracks[ a ][ i ].collapsed = !used;
                }
            }
        }
    }

    // 要素のセルの始まりと大きさ(またいだトラックの端から端まで)
    glm::vec2 document::layout_engine::grid_area( std::span<const grid_track_state> tracks, const grid_item& it, int axis ) noexcept
    {
        const grid_track_state& first = tracks[ static_cast<std::size_t>( it.start[ axis ] ) ];
        const grid_track_state& last = tracks[ static_cast<std::size_t>( it.start[ axis ] + it.span[ axis ] - 1 ) ];
        return glm::vec2( first.position, std::max( last.position + last.base - first.position, 0.0f ) );
    }

    document::layout_engine::grid_placed document::layout_engine::place_grid_item( const grid_work& w, const grid_item& it )
    {
        const glm::vec2 column = grid_area( w.tracks[ 0 ], it, 0 );
        const glm::vec2 row = grid_area( w.tracks[ 1 ], it, 1 );
        const glm::vec2 size( it.size.x, grid_item_size( it, 1, row.y, it.size.x ) );
        const glm::vec2 cell_start( column.x, row.x );
        const glm::vec2 cell_size( column.y, row.y );
        glm::vec2 offset;
        for( int a = 0; a < 2; ++a )
        {
            const float free = cell_size[ a ] - size[ a ] - it.margin_start[ a ] - it.margin_end[ a ];
            float shift = 0.0f;
            if( it.auto_start[ a ] || it.auto_end[ a ] )
            {
                shift = free > 0.0f ? ( it.auto_start[ a ] ? ( it.auto_end[ a ] ? free * 0.5f : free ) : 0.0f ) : 0.0f;
            }
            else if( it.alignment[ a ] == align::center )
            {
                shift = free * 0.5f;
            }
            else if( it.alignment[ a ] == align::end )
            {
                shift = free;
            }
            offset[ a ] = cell_start[ a ] + it.margin_start[ a ] + shift;
        }
        return { offset, size, cell_size };
    }

    // 5. 要素をセルの中に justify / align で置く
    void document::layout_engine::arrange_grid_items( u32 index, grid_work& w, glm::vec2 content )
    {
        node_data& n = m_doc.m_nodes[ index ];
        const edges inset = inner_edges( n.layout, n.visual, m_scale );
        const glm::vec2 origin( inset.left, inset.top );
        glm::vec2 extent( 0.0f );
        for( const grid_item& it : w.items )
        {
            const grid_placed placed = place_grid_item( w, it );
            compute( it.index, { placed.size, placed.cell }, true );
            node_data& c = m_doc.m_nodes[ it.index ];
            c.position = origin + placed.offset + relative_offset( c.layout, placed.cell );   // relative は置いた位置からずらす
            extent = glm::max( extent, c.position + placed.size );
            if( !c.layout.overflow.clips() )
            {
                extent = glm::max( extent, c.position + c.content_extent );
            }
        }
        place_absolute( index, extent );
        m_doc.m_nodes[ index ].content_extent = glm::max( extent, origin + content ) + glm::vec2( inset.right, inset.bottom );
    }

    // コンテナのベースライン: 一番上の行の、一番左の要素のもの(CSS と同じ)
    float document::layout_engine::grid_baseline( const grid_work& w )
    {
        const auto before = []( const grid_item& a, const grid_item& b ) { return a.start[ 1 ] != b.start[ 1 ] ? a.start[ 1 ] < b.start[ 1 ] : a.start[ 0 ] < b.start[ 0 ]; };
        const auto first = std::ranges::min_element( w.items, before );
        if( first == w.items.end() )
        {
            return undefined;
        }
        const grid_placed placed = place_grid_item( w, *first );
        return placed.offset.y + baseline_or_bottom( first->index, placed.size );
    }
}
