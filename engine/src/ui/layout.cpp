// ui::document のレイアウトの共通の部分: 大きさを求めて覚える、中身(文字・画像)の大きさ、余りの配り方、position::absolute

#include "ui/layout_engine.h"

#include <algorithm>

namespace ne::ui
{
    // 文字を幅 width で並べた結果。arrange なら描くものにする。測るだけのときは、描くものを残してもう 1 つの場所に並べる
    // (大きさが同じなら並べ直しを飛ばすので、測っただけの幅の並びを描いてはいけない)
    const text_layout& document::layout_engine::text_at( node_data& n, float width, bool arrange )
    {
        text_node& t = *n.text;
        const u32 drawn = t.final_entry;
        const u32 index = static_cast<u32>( &n - m_doc.m_nodes.data() );
        const auto use_entry = [ & ]( u32 i ) {
            if( arrange && i != drawn )
            {
                t.final_entry = i;
                m_doc.touch_paint( index );   // 描く並びが替わる
            }
        };
        // 幅が並びに効くのは、折り返す・揃える・終わりを「…」にする(CSS と同じく、折り返さず切り抜くときだけ)とき
        const bool ellipsis = n.text_format.ellipsis && !n.text_format.wrap && n.layout.overflow.clips();
        const bool uses_width = n.text_format.wrap || n.text_format.align != text_align::start || ellipsis;
        const float key = uses_width && defined( width ) && width != unbounded ? std::max( width, 0.0f ) : unbounded;
        for( u32 i = 0; i < t.entries.size(); ++i )
        {
            if( t.entries[ i ].version == n.version && t.entries[ i ].width == key && t.entries[ i ].scale == m_scale )
            {
                use_entry( i );
                return t.entries[ i ].layout;
            }
        }
        const u32 slot = arrange ? drawn : ( drawn + 1 ) % static_cast<u32>( t.entries.size() );
        text_node::entry& e = t.entries[ slot ];
        if( arrange )
        {
            m_doc.touch_paint( index );   // 描く並びを並べ直す
        }
        e.width = key;
        e.scale = m_scale;
        e.version = n.version;
        const std::string_view language = m_doc.effective_language( n );   // 漢字の字形を選ぶ言語(先祖の lang)
        // リッチテキストの範囲(スタイルの番号は範囲の番号 + 1。0 番は要素のスタイル)
        t.spans.clear();
        for( std::size_t k = 0; k < t.formats.size() && k < t.rich.size(); ++k )
        {
            const text_node::span_format& f = t.formats[ k ];
            t.spans.push_back( { .first = t.rich[ k ].first,
                                 .end = t.rich[ k ].end,
                                 .scale = n.text_format.size > 0.0f ? f.size / n.text_format.size : 1.0f,
                                 .weight = f.weight,
                                 .italic = f.italic,
                                 .letter_spacing = f.letter_spacing * m_scale,
                                 .style = static_cast<u32>( k + 1 ),
                                 .fonts = f.family.empty() ? std::span<const font* const>() : m_doc.fonts_for_family( f.family, language ),
                                 .object = f.object ? glm::max( f.object_size * m_scale, glm::vec2( 0.001f ) ) : glm::vec2( 0.0f ) } );
        }
        m_doc.m_text.layout( e.layout, t.shaping, t.text, m_doc.fonts_for( n.text_format, language ),
                             { .size = n.text_format.size * m_scale,
                               .line_height = n.text_format.line_height,
                               .max_width = key == unbounded ? 0.0f : std::max( key, 1.0f ),
                               .align = n.text_format.align,
                               .wrap = n.text_format.wrap,
                               .ellipsis = ellipsis,
                               .weight = n.text_format.weight,
                               .italic = n.text_format.italic,
                               .letter_spacing = n.text_format.letter_spacing * m_scale,
                               .max_lines = n.text_format.line_clamp,
                               .distance_field = t.effects,   // 縁取り・光彩を描くときだけ距離の表を作る
                               .spans = t.spans } );
        ++m_doc.m_statistics.text_layouts;
        return e.layout;
    }

    document::layout_engine::result document::layout_engine::evaluate( u32 index, const layout_input& requested, bool arrange )
    {
        node_data& n = m_doc.m_nodes[ index ];
        const layout_input input = cache_input( n, requested );
        if( const node_data::cache* cache = find_cache( n, input, arrange ) )
        {
            return { cache->size, cache->natural };
        }
        const box_limits limits = limits_of( n, input );
        const glm::vec2 known = known_size( n, input, limits );
        result r;
        if( arrange && ( !defined( known.x ) || !defined( known.y ) ) )
        {
            // 大きさを先に決めてから並べる
            const result measured = evaluate( index, { known, input.available }, false );
            r = { compute( index, { measured.size, input.available }, true ), measured.natural };
        }
        else if( !arrange && defined( known.x ) && defined( known.y ) )
        {
            r = { known, known };
        }
        else
        {
            r = size_to_content( n, { known, input.available }, limits, arrange );
        }
        store_cache( index, input, r, arrange );
        return r;
    }

    // 大きさが決まっていれば、使える大きさは min / max の割合にしか効かない。割合を使わなければ比べない
    // (親の大きさが変わっても、大きさの決まった子を並べ直さなくて済む)
    document::layout_input document::layout_engine::cache_input( const node_data& n, const layout_input& requested ) noexcept
    {
        layout_input input = requested;
        if( defined( input.known.x ) && defined( input.known.y ) )
        {
            const layout_style& l = n.layout;
            const auto percent = []( const length& v ) { return v.kind == length::unit::percent; };
            if( !percent( l.min_width ) && !percent( l.max_width ) && !percent( l.min_height ) && !percent( l.max_height ) )
            {
                input.available = glm::vec2( undefined );
            }
        }
        return input;
    }

    const document::node_data::cache* document::layout_engine::find_cache( const node_data& n, const layout_input& input, bool arrange ) const noexcept
    {
        const auto matches = [ & ]( const node_data::cache& c ) { return c.version == n.version && c.scale == m_scale && c.input == input; };
        if( arrange )
        {
            return matches( n.arrange ) ? &n.arrange : nullptr;
        }
        for( const node_data::cache& cache : n.measure )
        {
            if( matches( cache ) )
            {
                return &cache;
            }
        }
        return nullptr;
    }

    document::layout_engine::box_limits document::layout_engine::limits_of( const node_data& n, const layout_input& input ) const noexcept
    {
        const layout_style& s = n.layout;
        const edges inset = inner_edges( s, n.visual, m_scale );
        return { .inset = inset,
                 .inset_total = inset_size( inset ),
                 .min = { resolve_min( s.min_width, input.available.x ), resolve_min( s.min_height, input.available.y ) },
                 .max = { resolve_max( s.max_width, input.available.x ), resolve_max( s.max_height, input.available.y ) } };
    }

    // 中身が入る一番小さい大きさ。幅は折り返せる所ですべて折り返した幅、高さは known の幅での高さ
    float document::layout_engine::content_minimum( node_data& n, glm::vec2 known, glm::vec2 available, const edges& inset, int axis )
    {
        known[ axis ] = undefined;
        available[ axis ] = 0.0f;
        return measure_content( n, { known, available }, inset, false )[ axis ] + inset_size( inset )[ axis ];
    }

    // もう一方の軸の大きさから比で求める。min が auto で切り抜かない要素は、中身が入る大きさまで広げる(CSS と同じ。画像は中身の
    // 大きさを持たないので広げない)
    float document::layout_engine::size_from_ratio( node_data& n, glm::vec2 known, glm::vec2 available, const box_limits& limits, int axis )
    {
        const layout_style& s = n.layout;
        float size = axis == 0 ? known.y * s.aspect_ratio : known.x / s.aspect_ratio;
        if( !n.image && !s.overflow.clips() && ( axis == 0 ? s.min_width : s.min_height ).is_auto() )
        {
            size = std::max( size, content_minimum( n, known, available, limits.inset, axis ) );
        }
        return std::max( clamp( size, limits.min[ axis ], limits.max[ axis ] ), limits.inset_total[ axis ] );
    }

    // 指定された大きさと、aspect-ratio で決まる大きさ(決まらない軸は undefined)
    glm::vec2 document::layout_engine::known_size( node_data& n, const layout_input& input, const box_limits& limits )
    {
        const layout_style& s = n.layout;
        glm::vec2 known = input.known;
        if( !defined( known.x ) )
        {
            known.x = resolve( s.width, input.available.x );
        }
        if( !defined( known.y ) )
        {
            known.y = resolve( s.height, input.available.y );
        }
        for( int axis = 0; axis < 2; ++axis )
        {
            if( defined( known[ axis ] ) )
            {
                known[ axis ] = std::max( clamp( known[ axis ], limits.min[ axis ], limits.max[ axis ] ), limits.inset_total[ axis ] );
            }
        }
        // min-content・max-content の幅は、使える幅に依らず中身から決まる(fit-content は auto と同じ測り方で、引き伸ばさないだけ)
        if( !defined( known.x ) && ( s.width.kind == length::unit::min_content || s.width.kind == length::unit::max_content ) )
        {
            const float room = s.width.kind == length::unit::max_content ? unbounded : 0.0f;
            const float content = measure_content( n, { known, { room, input.available.y } }, limits.inset, false ).x + limits.inset_total.x;
            known.x = std::max( clamp( content, limits.min.x, limits.max.x ), limits.inset_total.x );
        }
        if( s.aspect_ratio > 0.0f && defined( known.x ) != defined( known.y ) )
        {
            const int axis = defined( known.x ) ? 1 : 0;
            known[ axis ] = size_from_ratio( n, known, input.available, limits, axis );
        }
        return known;
    }

    // 中身から大きさを決める(arrange なら子も並べる)
    document::layout_engine::result document::layout_engine::size_to_content( node_data& n, const layout_input& input, const box_limits& limits, bool arrange )
    {
        if( arrange )
        {
            ++m_doc.m_statistics.laid_out;
            n.size = input.known;   // 子を並べるとき(position::absolute の子)に使う
        }
        else
        {
            ++m_doc.m_statistics.measured;
        }
        const glm::vec2 content = measure_content( n, input, limits.inset, arrange );
        result r;
        for( int axis = 0; axis < 2; ++axis )
        {
            const float known = input.known[ axis ];
            r.natural[ axis ] = defined( known ) ? known : content[ axis ] + limits.inset_total[ axis ];
            r.size[ axis ] = defined( known ) ? known : std::max( clamp( r.natural[ axis ], limits.min[ axis ], limits.max[ axis ] ), limits.inset_total[ axis ] );
        }
        if( n.layout.aspect_ratio <= 0.0f && !defined( input.known.x ) && !defined( input.known.y ) && r.size.x != r.natural.x )
        {
            // min / max で幅が変わったら、高さはその幅で求め直す(文字は折り返し、画像は縦横比を保つ。CSS と同じ)
            const float height = measure_content( n, { { r.size.x, undefined }, input.available }, limits.inset, false ).y + limits.inset_total.y;
            r.natural.y = height;
            r.size.y = std::max( clamp( height, limits.min.y, limits.max.y ), limits.inset_total.y );
        }
        if( n.layout.aspect_ratio > 0.0f && !defined( input.known.x ) && !defined( input.known.y ) )
        {
            // どちらも決まっていなければ、中身の幅から高さを決める
            r.size.y = size_from_ratio( n, { r.size.x, undefined }, input.available, limits, 1 );
            r.natural.y = r.size.y;
        }
        if( arrange )
        {
            n.size = r.size;
            // 中身が減ったら、ずらした量を範囲へ収める(中身の外を見たままにしない)
            if( n.layout.overflow.scrolls() && m_scale > 0.0f && !m_measuring )
            {
                n.scroll = glm::clamp( n.scroll, glm::vec2( 0.0f ), scroll_room( n.layout.overflow, n.content_extent, n.size ) / m_scale );
            }
        }
        return r;
    }

    // 子のバージョンが変わっても compute() の中で比べ直すので、ここでは自分のバージョンだけを覚える
    void document::layout_engine::store_cache( u32 index, const layout_input& input, const result& r, bool arrange )
    {
        node_data& n = m_doc.m_nodes[ index ];
        node_data::cache& c = arrange ? n.arrange : n.measure[ n.next_measure ];
        if( !arrange )
        {
            n.next_measure = ( n.next_measure + 1 ) % static_cast<u32>( n.measure.size() );
        }
        c.input = input;
        c.size = r.size;
        c.natural = r.natural;
        c.version = n.version;
        c.scale = m_scale;
        if( arrange )
        {
            m_doc.touch_paint( index );   // 並べ直した(大きさ・子の位置・スクロールの範囲が変わったかもしれない)
        }
    }

    glm::vec2 document::layout_engine::measure_content( node_data& n, const layout_input& input, const edges& inset, bool arrange )
    {
        const glm::vec2 inset_total = inset_size( inset );
        const glm::vec2 inner_known( defined( input.known.x ) ? std::max( input.known.x - inset_total.x, 0.0f ) : undefined,
                                     defined( input.known.y ) ? std::max( input.known.y - inset_total.y, 0.0f ) : undefined );
        const glm::vec2 inner_available( defined( inner_known.x ) ? inner_known.x : std::max( input.available.x - inset_total.x, 0.0f ),
                                         defined( inner_known.y ) ? inner_known.y : std::max( input.available.y - inset_total.y, 0.0f ) );

        if( n.text )
        {
            if( m_doc.fonts_for( n.text_format, m_doc.effective_language( n ) ).empty() )
            {
                return glm::vec2( 0.0f );
            }
            float width = defined( inner_known.x ) ? inner_known.x : inner_available.x;
            if( !defined( inner_known.x ) && width <= 0.0f && n.text_format.wrap )
            {
                // 使える幅 0 は min-content(CSS と同じく語を途中で切らない): 一番長い語の幅で折り返す
                width = text_at( n, unbounded, false ).min_content_width();
            }
            const text_layout& layout = text_at( n, width, arrange );
            return layout.size();
        }
        if( n.image )
        {
            glm::vec2 natural = n.image->size * m_scale;
            if( natural.x > 0.0f && natural.y > 0.0f )
            {
                // 片方だけ決まっていれば縦横比を保つ
                if( defined( inner_known.x ) && !defined( inner_known.y ) )
                {
                    natural = glm::vec2( inner_known.x, inner_known.x * natural.y / natural.x );
                }
                else if( defined( inner_known.y ) && !defined( inner_known.x ) )
                {
                    natural = glm::vec2( inner_known.y * natural.x / natural.y, inner_known.y );
                }
            }
            return natural;
        }
        const u32 index = static_cast<u32>( &n - m_doc.m_nodes.data() );
        if( n.layout.display == display::grid )
        {
            return grid( index, inner_known, inner_available, arrange );
        }
        return flex( index, inner_known, inner_available, arrange );
    }

    float document::layout_engine::baseline_of( u32 index, glm::vec2 size )
    {
        node_data& n = m_doc.m_nodes[ index ];
        const node_data::baseline_cache& cached = n.baseline;
        if( cached.version == n.version && cached.scale == m_scale && cached.size == size )
        {
            return cached.value;
        }
        const edges inset = inner_edges( n.layout, n.visual, m_scale );
        const glm::vec2 inner = glm::max( size - inset_size( inset ), glm::vec2( 0.0f ) );
        float value = undefined;
        if( n.text )
        {
            if( !m_doc.fonts_for( n.text_format, m_doc.effective_language( n ) ).empty() )
            {
                const std::span<const text_line> lines = text_at( n, inner.x, false ).lines();
                value = lines.empty() ? undefined : lines.front().baseline;
            }
        }
        else if( n.layout.display == display::grid )
        {
            grid( index, inner, inner, false, &value );
        }
        else if( !n.image )
        {
            flex( index, inner, inner, false, &value );
        }
        value += inset.top;   // undefined(NaN)なら undefined のまま
        n.baseline = { .size = size, .version = n.version, .scale = m_scale, .value = value };
        return value;
    }

    float document::layout_engine::baseline_or_bottom( u32 index, glm::vec2 size )
    {
        const float value = baseline_of( index, size );
        return defined( value ) ? value : size.y;
    }

    document::layout_engine::free_space document::layout_engine::distribute_free_space( justify j, float free, std::size_t n ) noexcept
    {
        const float count = static_cast<float>( n );
        switch( j )
        {
        case justify::normal:
        case justify::stretch:
        case justify::start: return {};
        case justify::center: return { free * 0.5f, 0.0f };
        case justify::end: return { free, 0.0f };
        case justify::space_between: return { 0.0f, free > 0.0f && n > 1 ? free / ( count - 1.0f ) : 0.0f };
        case justify::space_around:
        {
            const float between = free > 0.0f && n > 0 ? free / count : 0.0f;
            return { free > 0.0f ? between * 0.5f : free * 0.5f, between };
        }
        case justify::space_evenly:
        {
            const float between = free > 0.0f ? free / ( count + 1.0f ) : 0.0f;
            return { free > 0.0f ? between : free * 0.5f, between };
        }
        }
        return {};
    }

    glm::vec2 document::layout_engine::relative_offset( const layout_style& s, glm::vec2 reference ) const noexcept
    {
        if( s.position != position::relative )
        {
            return glm::vec2( 0.0f );
        }
        const edge_flags& on = s.inset_specified;
        return glm::vec2( on.left || !on.right ? s.inset.left.resolve( reference.x, m_scale ) : -s.inset.right.resolve( reference.x, m_scale ),
                          on.top || !on.bottom ? s.inset.top.resolve( reference.y, m_scale ) : -s.inset.bottom.resolve( reference.y, m_scale ) );
    }

    void document::layout_engine::place_absolute( u32 index, glm::vec2& extent )
    {
        node_data& n = m_doc.m_nodes[ index ];
        const edges border = border_edges( n.visual, m_scale );
        const glm::vec2 border_origin( border.left, border.top );
        const glm::vec2 box_size = n.size - glm::vec2( border.horizontal(), border.vertical() );
        for( u32 child = n.first_child; child != no_node; child = m_doc.m_nodes[ child ].next )
        {
            const layout_style& s = m_doc.m_nodes[ child ].layout;
            if( s.display == display::none || s.position != position::absolute )
            {
                continue;
            }
            const edges e{ s.inset.left.resolve( box_size.x, m_scale ), s.inset.top.resolve( box_size.y, m_scale ),
                           s.inset.right.resolve( box_size.x, m_scale ), s.inset.bottom.resolve( box_size.y, m_scale ) };
            const edge_flags on = s.inset_specified;
            // 左右(上下)の両方を書き、大きさが auto なら間いっぱいに伸ばす(CSS と同じ)
            const glm::vec2 stretched( on.left && on.right && s.width.is_auto() ? std::max( box_size.x - e.left - e.right, 0.0f ) : undefined,
                                       on.top && on.bottom && s.height.is_auto() ? std::max( box_size.y - e.top - e.bottom, 0.0f ) : undefined );
            const glm::vec2 size = compute( child, { stretched, box_size }, true );
            node_data& c = m_doc.m_nodes[ child ];
            // right / bottom だけを書いたらその辺を基準にする。両方なら left / top が勝つ
            const glm::vec2 position( on.right && !on.left ? box_size.x - e.right - size.x : e.left,
                                      on.bottom && !on.top ? box_size.y - e.bottom - size.y : e.top );
            c.position = border_origin + position;
            extent = glm::max( extent, border_origin + position + size );
            if( !c.layout.overflow.clips() )
            {
                extent = glm::max( extent, c.position + c.content_extent );
            }
        }
    }
}
