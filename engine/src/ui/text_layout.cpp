// ui::text_system の並べ方: 文字に分けて分類する(フォールバック・範囲のスタイル・折り返せる位置)→ シェーピング → 行に分ける → 字を置く。
// text_layout の問い合わせ(行、キャレット、位置)も

#include "ui/text_system_impl.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace ne::ui
{
    using detail::codepoint;
    using detail::shaped_glyph;
    using detail::cached_glyph;

    void text_layout::clear() noexcept
    {
        m_glyphs.clear();
        m_lines.clear();
        m_stops.clear();
        m_objects.clear();
        m_runs.clear();
        m_size = glm::vec2( 0.0f );
        m_min_content = 0.0f;
    }

    u32 text_layout::line_of( u32 byte ) const noexcept
    {
        for( std::size_t i = 0; i < m_lines.size(); ++i )
        {
            const text_line& l = m_lines[ i ];
            const bool last = i + 1 == m_lines.size();
            const bool wrapped_into_next = !last && m_lines[ i + 1 ].first_byte == l.end_byte;   // 折り返し(改行ではない)
            if( byte < l.end_byte || ( byte == l.end_byte && ( last || !wrapped_into_next ) ) )
            {
                return static_cast<u32>( byte < l.first_byte && i > 0 ? i - 1 : i );
            }
        }
        return m_lines.empty() ? 0 : static_cast<u32>( m_lines.size() - 1 );
    }

    float text_layout::caret_x( u32 byte, u32 line ) const noexcept
    {
        if( line >= m_lines.size() )
        {
            return 0.0f;
        }
        const text_line& l = m_lines[ line ];
        float x = l.stop_count > 0 ? m_stops[ l.first_stop ].x : 0.0f;
        for( u32 i = 0; i < l.stop_count; ++i )
        {
            const text_caret_stop& stop = m_stops[ l.first_stop + i ];
            if( stop.byte > byte )
            {
                break;
            }
            x = stop.x;
        }
        return x;
    }

    u32 text_layout::position_in_line( u32 line, float x ) const noexcept
    {
        if( line >= m_lines.size() )
        {
            return 0;
        }
        const text_line& l = m_lines[ line ];
        u32 best = l.first_byte;
        float best_distance = std::numeric_limits<float>::max();
        for( u32 i = 0; i < l.stop_count; ++i )
        {
            const text_caret_stop& stop = m_stops[ l.first_stop + i ];
            const float distance = std::abs( stop.x - x );
            if( distance < best_distance )
            {
                best_distance = distance;
                best = stop.byte;
            }
        }
        return best;
    }

    u32 text_layout::position_at( glm::vec2 point ) const noexcept
    {
        if( m_lines.empty() )
        {
            return 0;
        }
        u32 line = static_cast<u32>( m_lines.size() - 1 );
        for( std::size_t i = 0; i < m_lines.size(); ++i )
        {
            if( point.y < m_lines[ i ].top + m_lines[ i ].height )
            {
                line = static_cast<u32>( i );
                break;
            }
        }
        return position_in_line( line, point.x );
    }

    // --- 文字の分類(折り返し) ---

    namespace
    {
        // UTF-8 を文字に分ける(壊れた並びは U+FFFD にする)
        void decode_utf8( std::string_view text, std::vector<codepoint>& out )
        {
            out.clear();
            const auto* s = reinterpret_cast<const unsigned char*>( text.data() );
            const std::size_t n = text.size();
            std::size_t i = 0;
            while( i < n )
            {
                const unsigned char c = s[ i ];
                u32 length = 1;
                char32_t value = 0xFFFD;
                if( c < 0x80 )
                {
                    value = c;
                }
                else if( ( c >> 5 ) == 0x6 && i + 1 < n && ( s[ i + 1 ] & 0xC0 ) == 0x80 )
                {
                    value = ( char32_t( c & 0x1F ) << 6 ) | ( s[ i + 1 ] & 0x3F );
                    length = 2;
                }
                else if( ( c >> 4 ) == 0xE && i + 2 < n && ( s[ i + 1 ] & 0xC0 ) == 0x80 && ( s[ i + 2 ] & 0xC0 ) == 0x80 )
                {
                    value = ( char32_t( c & 0x0F ) << 12 ) | ( char32_t( s[ i + 1 ] & 0x3F ) << 6 ) | ( s[ i + 2 ] & 0x3F );
                    length = 3;
                }
                else if( ( c >> 3 ) == 0x1E && i + 3 < n && ( s[ i + 1 ] & 0xC0 ) == 0x80 && ( s[ i + 2 ] & 0xC0 ) == 0x80 &&
                         ( s[ i + 3 ] & 0xC0 ) == 0x80 )
                {
                    value = ( char32_t( c & 0x07 ) << 18 ) | ( char32_t( s[ i + 1 ] & 0x3F ) << 12 ) | ( char32_t( s[ i + 2 ] & 0x3F ) << 6 ) |
                            ( s[ i + 3 ] & 0x3F );
                    length = 4;
                }
                out.push_back( { value, static_cast<u32>( i ), length } );
                i += length;
            }
        }

        bool is_space( char32_t c ) noexcept
        {
            return c == U' ' || c == U'\t' || c == 0x3000 || c == 0x00A0;
        }

        // 字を持たない制御文字や結合する文字(前の文字と同じフォントで並べる)
        bool follows_previous_font( char32_t c ) noexcept
        {
            return is_space( c ) || c < 0x20 || ( c >= 0x0300 && c <= 0x036F ) || ( c >= 0xFE00 && c <= 0xFE0F ) || c == 0x200D ||
                   ( c >= 0xE0100 && c <= 0xE01EF ) || ( c >= 0x3099 && c <= 0x309A );
        }

        // 日本語・中国語の文字(文字と文字の間で折り返せる)
        bool is_cjk( char32_t c ) noexcept
        {
            return ( c >= 0x2E80 && c <= 0x2FFF ) || ( c >= 0x3000 && c <= 0x30FF ) || ( c >= 0x31C0 && c <= 0x31FF ) ||
                   ( c >= 0x3400 && c <= 0x4DBF ) || ( c >= 0x4E00 && c <= 0x9FFF ) || ( c >= 0xF900 && c <= 0xFAFF ) ||
                   ( c >= 0xFF00 && c <= 0xFFEF ) || ( c >= 0x20000 && c <= 0x3FFFF );
        }

        bool contains( std::u32string_view set, char32_t c ) noexcept
        {
            return set.find( c ) != std::u32string_view::npos;
        }

        // 行頭に来てはいけない文字(閉じ括弧、句読点、小さい仮名、長音など。禁則)
        bool no_break_before( char32_t c ) noexcept
        {
            constexpr std::u32string_view set =
                U")]}>,.!?:;%"
                U"、。，．・：；？！ー゛゜ヽヾゝゞ々〻‐゠–〜～…‥"
                U"）〕］｝〉》」』】〙〗〟’”｠»"
                U"ぁぃぅぇぉっゃゅょゎゕゖァィゥェォッャュョヮヵヶ";
            return contains( set, c ) || ( c >= 0x31F0 && c <= 0x31FF );
        }

        // 行末に来てはいけない文字(開き括弧)
        bool no_break_after( char32_t c ) noexcept
        {
            constexpr std::u32string_view set = U"([{<（〔［｛〈《「『【〘〖〝‘“｟«";
            return contains( set, c );
        }

        // text[ i - 1 ] と text[ i ] の間で折り返してよいか
        bool can_break_before( std::span<const codepoint> text, std::size_t i ) noexcept
        {
            if( i == 0 || i >= text.size() )
            {
                return false;
            }
            const char32_t previous = text[ i - 1 ].value;
            const char32_t current = text[ i ].value;
            if( is_space( current ) )
            {
                return false;   // 空白は行末にぶら下げる
            }
            if( is_space( previous ) )
            {
                return true;
            }
            if( no_break_before( current ) || no_break_after( previous ) )
            {
                return false;
            }
            return is_cjk( previous ) || is_cjk( current );
        }
    }

    // --- シェーピングの使い回し ---

    shaped_text::shaped_text() = default;
    shaped_text::~shaped_text() = default;
    shaped_text::shaped_text( shaped_text&& other ) noexcept = default;
    shaped_text& shaped_text::operator=( shaped_text&& other ) noexcept = default;

    void shaped_text::clear() noexcept
    {
        if( m_data )
        {
            m_data->valid = false;
        }
    }

    namespace
    {
        // 範囲のスタイルのうちシェーピングに効くもの(fonts は中身で比べる)
        bool same_span( const text_span& a, const text_span& b ) noexcept
        {
            return a.first == b.first && a.end == b.end && a.scale == b.scale && a.weight == b.weight && a.italic == b.italic && a.letter_spacing == b.letter_spacing &&
                   a.style == b.style && a.object == b.object &&
                   std::ranges::equal( a.fonts, b.fonts );
        }
    }

    bool shaped_text::data::matches( std::string_view utf8, std::span<const font* const> all_fonts, u32 base_count, const text_options& options,
                                     float glyph_size ) const noexcept
    {
        const auto same_font = []( const used_font& u, const font* f ) { return u.f == f && ( !f || u.id == f->id() ); };
        return valid && size == glyph_size && weight == options.weight && italic == options.italic && letter_spacing == options.letter_spacing &&
               base_font_count == base_count && text == utf8 &&
               std::ranges::equal( fonts, all_fonts, same_font ) && std::ranges::equal( spans, options.spans, same_span );
    }

    void shaped_text::data::assign( std::string_view utf8, std::span<const font* const> all_fonts, u32 base_count, const text_options& options,
                                    float glyph_size )
    {
        valid = true;
        text.assign( utf8 );
        fonts.clear();
        for( const font* f : all_fonts )
        {
            fonts.push_back( { f, f ? f->id() : guid{} } );
        }
        base_font_count = base_count;
        size = glyph_size;
        weight = options.weight;
        italic = options.italic;
        letter_spacing = options.letter_spacing;
        span_fonts.clear();
        for( const text_span& span : options.spans )
        {
            span_fonts.insert( span_fonts.end(), span.fonts.begin(), span.fonts.end() );
        }
        spans.assign( options.spans.begin(), options.spans.end() );
        std::size_t at = 0;
        for( text_span& span : spans )   // 渡された並びではなく、自分のコピーを指す
        {
            span.fonts = std::span<const font* const>( span_fonts ).subspan( at, span.fonts.size() );
            at += span.fonts.size();
        }
    }

    // --- 並べる ---

    namespace
    {
        // 文字に合わせた大きさの要素は、余白を足して引く計算の誤差でごくわずかに狭くなることがある
        constexpr float width_rounding = 0.05f;
    }

    // フォントとその太さ・斜体の HarfBuzz のフォント(フォントが持つ。初めての組なら作る)
    const text_system::impl::font_variant& text_system::impl::font_at( const layout_context& c, u32 font_index, float weight, bool italic )
    {
        for( const font_variant& v : font_variants )
        {
            if( v.font == font_index && v.weight == weight && v.italic == italic )
            {
                return v;
            }
        }
        const font& f = *c.fonts[ font_index ];
        const u16 key = font_variant_key( f, weight, italic );
        return font_variants.emplace_back( font_variant{ font_index, weight, italic, key, f.internal().variant( key ) } );
    }

    // 文字に分け、文字ごとのフォント(フォールバック)・範囲のスタイル・折り返せる位置を決める
    void text_system::impl::classify( const layout_context& c )
    {
        decode_utf8( c.utf8, codepoints );
        const std::size_t n = codepoints.size();
        codepoint_font.assign( n, 0 );
        break_before.assign( n, false );
        byte_to_codepoint.assign( c.utf8.size() + 1, static_cast<u32>( n ) );
        for( std::size_t i = 0; i < n; ++i )
        {
            const codepoint& cp = codepoints[ i ];
            for( u32 b = 0; b < cp.length; ++b )
            {
                byte_to_codepoint[ cp.byte + b ] = static_cast<u32>( i );
            }
            break_before[ i ] = can_break_before( codepoints, i );
        }

        // 範囲のスタイル(後のものが前のものを上書きする)
        codepoint_span.assign( n, 0 );
        const auto codepoint_at = [ & ]( u32 byte ) { return byte_to_codepoint[ std::min<std::size_t>( byte, c.utf8.size() ) ]; };
        for( std::size_t k = 0; k < c.options.spans.size(); ++k )
        {
            const text_span& span = c.options.spans[ k ];
            for( u32 i = codepoint_at( span.first ); i < codepoint_at( span.end ) && i < n; ++i )
            {
                codepoint_span[ i ] = static_cast<u32>( k + 1 );
            }
        }

        // 文字ごとのフォント(フォールバック): 範囲にフォントの並びがあればその中から、無ければ layout() に渡した並びから
        // 最初にその字を持つもの(どれも持たなければ並びの先頭)。番号は c.fonts の番号
        const auto index_of = [ & ]( const font* f ) {
            return static_cast<u32>( std::ranges::find( c.fonts, f ) - c.fonts.begin() );
        };
        u32 previous_font = 0;
        for( std::size_t i = 0; i < n; ++i )
        {
            const codepoint& cp = codepoints[ i ];
            u32 chosen = previous_font;
            if( !follows_previous_font( cp.value ) )
            {
                const text_span* span = c.span_of( codepoint_span[ i ] );
                const std::span<const font* const> candidates =
                    span && !span->fonts.empty() ? span->fonts : c.fonts.first( c.base_font_count );
                const auto found = std::ranges::find_if( candidates, [ & ]( const font* f ) { return f && f->has_glyph( cp.value ); } );
                const font* use = found != candidates.end() ? *found : candidates.front();
                chosen = use ? index_of( use ) : 0;
            }
            codepoint_font[ i ] = chosen;
            previous_font = chosen;
        }
        // 物の前後は折り返せる(行頭に来てはいけない文字の前と、空白の前は除く)。物の中では折り返さない
        for( std::size_t i = 1; i < n; ++i )
        {
            const text_span* current = c.span_of( codepoint_span[ i ] );
            const text_span* previous = c.span_of( codepoint_span[ i - 1 ] );
            const bool current_object = current && current->object != glm::vec2( 0.0f );
            const bool previous_object = previous && previous->object != glm::vec2( 0.0f );
            if( current_object && previous_object && codepoint_span[ i ] == codepoint_span[ i - 1 ] )
            {
                break_before[ i ] = false;
            }
            else if( current_object )
            {
                break_before[ i ] = !is_space( codepoints[ i - 1 ].value ) ? !no_break_after( codepoints[ i - 1 ].value ) : true;
            }
            else if( previous_object )
            {
                break_before[ i ] = !is_space( codepoints[ i ].value ) && !no_break_before( codepoints[ i ].value );
            }
        }
    }

    // 段落の文字 [first, end) を、フォントと大きさ・太さ・斜体・字の間が同じ文字の続きごとに HarfBuzz で並べて out の後ろに足す(前後の文字は文脈として渡す)。
    // 物は範囲ごとに1つの字にする
    void text_system::impl::shape( const layout_context& c, std::size_t first, std::size_t end, std::vector<shaped_glyph>& out )
    {
        const auto same_run = [ & ]( std::size_t a, std::size_t b ) {
            if( codepoint_span[ a ] == codepoint_span[ b ] )
            {
                return codepoint_font[ a ] == codepoint_font[ b ];
            }
            const text_span* sa = c.span_of( codepoint_span[ a ] );
            const text_span* sb = c.span_of( codepoint_span[ b ] );
            const bool object = ( sa && sa->object != glm::vec2( 0.0f ) ) || ( sb && sb->object != glm::vec2( 0.0f ) );
            return !object && codepoint_font[ a ] == codepoint_font[ b ] && c.size_of( sa ) == c.size_of( sb ) && c.weight_of( sa ) == c.weight_of( sb ) &&
                   c.italic_of( sa ) == c.italic_of( sb ) && c.spacing_of( sa ) == c.spacing_of( sb );
        };
        for( std::size_t run = first; run < end; )
        {
            std::size_t run_end = run + 1;
            while( run_end < end && same_run( run, run_end ) )
            {
                ++run_end;
            }
            const u32 run_byte = codepoints[ run ].byte;
            const u32 run_end_byte = run_end < codepoints.size() ? codepoints[ run_end ].byte : c.end_byte();
            const text_span* span = c.span_of( codepoint_span[ run ] );
            const float glyph_size = c.size_of( span );

            if( span && span->object != glm::vec2( 0.0f ) )
            {
                shaped_glyph g;
                g.cluster = run_byte;
                g.advance = std::max( span->object.x, 0.0f );
                g.size = glyph_size;
                g.style = span->style;
                g.object = codepoint_span[ run ] - 1;
                g.break_before = break_before[ run ];
                out.push_back( g );
                run = run_end;
                continue;
            }

            const u32 font_index = codepoint_font[ run ];
            const font_variant& variant = font_at( c, font_index, c.weight_of( span ), c.italic_of( span ) );
            const float spacing = c.spacing_of( span );
            const float scale = c.scale_of( font_index, glyph_size );
            hb_buffer_t* hb = buffer.get();
            hb_buffer_clear_contents( hb );
            hb_buffer_add_utf8( hb, c.utf8.data(), static_cast<int>( c.utf8.size() ), run_byte, static_cast<int>( run_end_byte - run_byte ) );
            hb_buffer_guess_segment_properties( hb );
            // 字の間を空ける・詰めるなら、2 字を 1 つの形にする合字は使わない(その間だけ空かないため。CSS と同じ)
            constexpr hb_feature_t no_ligatures[] = { { HB_TAG( 'l', 'i', 'g', 'a' ), 0, HB_FEATURE_GLOBAL_START, HB_FEATURE_GLOBAL_END },
                                                      { HB_TAG( 'c', 'l', 'i', 'g' ), 0, HB_FEATURE_GLOBAL_START, HB_FEATURE_GLOBAL_END } };
            hb_shape( variant.hb, hb, spacing != 0.0f ? no_ligatures : nullptr, spacing != 0.0f ? static_cast<unsigned>( std::size( no_ligatures ) ) : 0u );

            unsigned count = 0;
            const hb_glyph_info_t* infos = hb_buffer_get_glyph_infos( hb, &count );
            const hb_glyph_position_t* positions = hb_buffer_get_glyph_positions( hb, &count );
            u32 previous_cluster = std::numeric_limits<u32>::max();
            for( unsigned i = 0; i < count; ++i )
            {
                const u32 cluster = infos[ i ].cluster;
                const u32 cp = std::min( byte_to_codepoint[ std::min<std::size_t>( cluster, c.utf8.size() ) ], static_cast<u32>( codepoints.size() - 1 ) );
                const text_span* glyph_span = c.span_of( codepoint_span[ cp ] );
                shaped_glyph g;
                g.font = font_index;
                g.glyph = infos[ i ].codepoint;
                g.cluster = cluster;
                g.advance = static_cast<float>( positions[ i ].x_advance ) * scale;
                g.offset = glm::vec2( static_cast<float>( positions[ i ].x_offset ), static_cast<float>( positions[ i ].y_offset ) ) * scale;
                g.size = glyph_size;
                g.variant = variant.key;
                g.hb = variant.hb;
                g.spacing = i + 1 == count || infos[ i + 1 ].cluster != cluster ? spacing : 0.0f;   // 字の塊の最後の字に足す
                g.advance += g.spacing;
                g.style = glyph_span ? glyph_span->style : 0;
                g.break_before = cluster != previous_cluster && break_before[ cp ];
                g.space = is_space( codepoints[ cp ].value );
                previous_cluster = cluster;
                out.push_back( g );
            }
            run = run_end;
        }
    }

    // 折り返せる所の間の一番長い幅(CSS の min-content。行末の空白は数えない)
    float text_system::impl::min_content() const noexcept
    {
        float widest = 0.0f;
        float segment = 0.0f;
        float spaces = 0.0f;
        for( std::size_t i = 0; i < shaped.size(); ++i )
        {
            const shaped_glyph& g = shaped[ i ];
            if( g.break_before && i > 0 )
            {
                segment = 0.0f;
                spaces = 0.0f;
            }
            if( g.space )
            {
                spaces += g.advance;
            }
            else
            {
                segment += spaces + g.advance;
                spaces = 0.0f;
                widest = std::max( widest, segment - g.spacing );
            }
        }
        return widest;
    }

    // 折り返し: 幅を超えたら、最後に折り返せた位置で行を変える(無ければその字の前で変える)
    // 行数の上限(max_lines)の最後の行で、まだ続きがあれば(more は次の段落があること)、残りをまとめて 1 行にし、終わりを「…」にする
    void text_system::impl::break_lines( line_sink& sink, u32 first_byte, u32 end_byte, bool more )
    {
        const auto last_line = [ & ] { return sink.c.options.max_lines != 0 && sink.out.m_lines.size() + 1 >= sink.c.options.max_lines; };
        std::size_t line_start = 0;
        std::size_t last_break = 0;
        float x = 0.0f;
        for( std::size_t i = 0; i < shaped.size(); ++i )
        {
            const shaped_glyph& g = shaped[ i ];
            if( g.break_before && i > line_start )
            {
                last_break = i;
            }
            if( !g.space && i > line_start && x + g.advance - g.spacing > sink.c.wrap_width )
            {
                if( last_line() )
                {
                    truncate_line( sink, { .first = line_start, .last = shaped.size(), .first_byte = shaped[ line_start ].cluster, .end_byte = end_byte } );
                    return;
                }
                const std::size_t cut = last_break > line_start ? last_break : i;
                emit_line( sink, { .first = line_start, .last = cut, .first_byte = shaped[ line_start ].cluster, .end_byte = shaped[ cut ].cluster } );
                line_start = cut;
                last_break = 0;
                x = 0.0f;
                for( std::size_t j = cut; j < i; ++j )
                {
                    x += shaped[ j ].advance;
                }
            }
            x += g.advance;
        }
        const line_span rest{ .first = line_start,
                              .last = shaped.size(),
                              .first_byte = shaped.empty() ? first_byte : shaped[ line_start ].cluster,
                              .end_byte = end_byte };
        if( more && last_line() )
        {
            truncate_line( sink, rest );
        }
        else
        {
            emit_line( sink, rest );
        }
    }

    // 「…」の字を out の後ろに足す(要素の大きさ・太さとスタイル 0 番。字を持つ最初のフォント。どれにも無ければ ... )
    void text_system::impl::append_ellipsis( const layout_context& c, u32 cluster, std::vector<shaped_glyph>& out )
    {
        const std::span<const font* const> candidates = c.fonts.first( c.base_font_count );
        const auto found = std::ranges::find_if( candidates, []( const font* f ) { return f && f->has_glyph( U'…' ); } );
        const bool has_ellipsis = found != candidates.end();
        const u32 font_index = has_ellipsis ? static_cast<u32>( found - candidates.begin() ) : 0;
        const font_variant& variant = font_at( c, font_index, c.options.weight, c.options.italic );
        shaped_glyph g;
        g.font = font_index;
        g.cluster = cluster;
        g.size = c.size;
        g.variant = variant.key;
        g.hb = variant.hb;
        if( hb_codepoint_t id = 0; hb_font_get_nominal_glyph( variant.hb, has_ellipsis ? U'…' : U'.', &id ) )
        {
            g.glyph = id;
            g.advance = static_cast<float>( hb_font_get_glyph_h_advance( variant.hb, id ) ) * c.scale_of( font_index, c.size );
            out.insert( out.end(), has_ellipsis ? 1 : 3, g );
        }
    }

    // span を、終わりを「…」にして 1 行に置く。max_width に入るまで、字の塊(同じ cluster の字)を終わりから省く。
    // 最初の塊は残す(CSS と同じ。それも入らなければはみ出す)
    void text_system::impl::truncate_line( line_sink& sink, const line_span& span )
    {
        const float room = sink.c.options.max_width > 0.0f ? sink.c.options.max_width + width_rounding : std::numeric_limits<float>::infinity();
        const std::span<const shaped_glyph> source = shaped.subspan( span.first, span.last - span.first );
        std::vector<shaped_glyph> mark;
        append_ellipsis( sink.c, span.first_byte, mark );
        float used = 0.0f;
        for( const shaped_glyph& g : mark )
        {
            used += g.advance;
        }
        // 「…」と一緒に入る字の塊の終わり
        std::size_t kept = 0;
        for( std::size_t i = 0; i < source.size(); )
        {
            std::size_t next = i;
            float cluster_width = 0.0f;
            while( next < source.size() && source[ next ].cluster == source[ i ].cluster )
            {
                cluster_width += source[ next++ ].advance;
            }
            if( kept > 0 && used + cluster_width > room )
            {
                break;
            }
            used += cluster_width;
            kept = next;
            i = next;
        }
        while( kept > 1 && source[ kept - 1 ].space )
        {
            --kept;   // 「…」の前に空白を残さない
        }
        truncated.assign( source.begin(), source.begin() + static_cast<std::ptrdiff_t>( kept ) );
        for( shaped_glyph& g : mark )
        {
            g.cluster = kept < source.size() ? source[ kept ].cluster : span.end_byte;   // 省いた所の始まり
        }
        truncated.insert( truncated.end(), mark.begin(), mark.end() );
        const std::span<const shaped_glyph> original = std::exchange( shaped, std::span<const shaped_glyph>( truncated ) );
        emit_line( sink, { .first = 0, .last = truncated.size(), .first_byte = span.first_byte, .end_byte = span.end_byte } );
        shaped = original;
    }

    // 行の高さは、全体の大きさの字(CSS の strut)と行の中の字・物を囲む大きさ
    text_system::impl::line_metrics text_system::impl::measure_line( const layout_context& c, const line_span& span ) const noexcept
    {
        line_metrics m{ .visible_end = span.last, .width = 0.0f, .box = c.line_box( c.size ) };
        while( m.visible_end > span.first && shaped[ m.visible_end - 1 ].space )
        {
            --m.visible_end;   // 行末の空白は幅に数えない
        }
        for( std::size_t i = span.first; i < span.last; ++i )
        {
            const shaped_glyph& g = shaped[ i ];
            if( i < m.visible_end )
            {
                m.width += i + 1 == m.visible_end ? g.advance - g.spacing : g.advance;   // 行の終わりには字の間を足さない
            }
            glm::vec2 b = m.box;
            if( g.is_object() )
            {
                const float center = c.object_center( g.size );
                const float half = std::max( c.options.spans[ g.object ].object.y, 0.0f ) * 0.5f;
                b = glm::vec2( center - half, center + half );
            }
            else if( g.size != c.size )
            {
                b = c.line_box( g.size );
            }
            m.box = glm::vec2( std::min( m.box.x, b.x ), std::max( m.box.y, b.y ) );
        }
        return m;
    }

    // キャレットを置ける位置: 字の塊の初め(行末の空白も含む)と行の終わり
    void text_system::impl::add_caret_stops( text_layout& out, text_line& line, const line_span& span, float pen ) const
    {
        line.first_stop = static_cast<u32>( out.m_stops.size() );
        const auto add_stop = [ & ]( u32 byte, float x ) {
            if( out.m_stops.size() == line.first_stop || out.m_stops.back().byte != byte )
            {
                out.m_stops.push_back( { byte, x } );
            }
        };
        for( std::size_t i = span.first; i < span.last; ++i )
        {
            add_stop( shaped[ i ].cluster, pen );
            pen += i + 1 == span.last ? shaped[ i ].advance - shaped[ i ].spacing : shaped[ i ].advance;
        }
        add_stop( span.end_byte, pen );
        line.stop_count = static_cast<u32>( out.m_stops.size() ) - line.first_stop;
    }

    // 字と物を置き、スタイルの番号と大きさが同じ字の続きを text_run にする(下線・取り消し線)
    void text_system::impl::place_line( line_sink& sink, const text_line& line, std::size_t first, std::size_t last, float pen )
    {
        const layout_context& c = sink.c;
        text_layout& out = sink.out;
        text_run* run = nullptr;
        float run_size = 0.0f;
        for( std::size_t i = first; i < last; ++i )
        {
            const shaped_glyph& g = shaped[ i ];
            if( g.is_object() )
            {
                const glm::vec2 object = glm::max( c.options.spans[ g.object ].object, glm::vec2( 0.0f ) );
                const float center = line.baseline + c.object_center( g.size );
                out.m_objects.push_back( { .bounds = { glm::vec2( pen, center - object.y * 0.5f ), glm::vec2( pen + object.x, center + object.y * 0.5f ) },
                                           .span = g.object,
                                           .cluster = g.cluster } );
                run = nullptr;
            }
            else
            {
                place_glyph( sink, g, pen, line.baseline );
                if( !run || run->style != g.style || run_size != g.size )
                {
                    const float scale = g.size / c.primary_em;
                    run = &out.m_runs.emplace_back();
                    run->x0 = pen;
                    run->style = g.style;
                    run->underline_thickness = c.primary.underline_thickness * scale;
                    run->underline = line.baseline - c.primary.underline_offset * scale + run->underline_thickness * 0.5f;
                    run->strikeout_thickness = c.primary.strikeout_thickness * scale;
                    run->strikeout = line.baseline - c.primary.strikeout_offset * scale + run->strikeout_thickness * 0.5f;
                    run_size = g.size;
                }
                run->x1 = pen + ( i + 1 == last ? g.advance - g.spacing : g.advance );
            }
            pen += g.advance;
        }
    }

    // span を1行として out に置き、sink の積む位置を進める
    void text_system::impl::emit_line( line_sink& sink, const line_span& span )
    {
        const text_options& o = sink.c.options;
        const line_metrics m = measure_line( sink.c, span );
        const bool aligned = o.max_width > 0.0f && o.align != text_align::start;
        const float pen = aligned ? ( o.max_width - m.width ) * ( o.align == text_align::center ? 0.5f : 1.0f ) : 0.0f;

        text_line line;
        line.first_glyph = static_cast<u32>( sink.out.m_glyphs.size() );
        line.baseline = sink.top - m.box.x;
        line.top = sink.top;
        line.height = m.box.y - m.box.x;
        line.width = m.width;
        line.first_byte = span.first_byte;
        line.end_byte = span.end_byte;
        add_caret_stops( sink.out, line, span, pen );
        place_line( sink, line, span.first, m.visible_end, pen );
        line.glyph_count = static_cast<u32>( sink.out.m_glyphs.size() ) - line.first_glyph;
        sink.out.m_lines.push_back( line );
        sink.widest = std::max( sink.widest, aligned ? o.max_width : m.width );
        sink.top += line.height;
    }

    // 字1つを置く(初めての字なら輪郭のデータ、distance_field なら距離の表も作る)。輪郭の無い字(空白など)は置かない
    void text_system::impl::place_glyph( line_sink& sink, const shaped_glyph& g, float pen, float baseline )
    {
        const layout_context& c = sink.c;
        glyph_atlas& atlas = sink.atlas;
        text_layout& out = sink.out;
        const font& f = *c.fonts[ g.font ];
        cached_glyph& cached = glyph( atlas, f, g.variant, g.hb, g.glyph );
        if( c.options.distance_field )
        {
            distance_field( atlas, f, g.hb, g.glyph, cached );
        }
        if( cached.empty )
        {
            return;
        }
        // フォントの単位(y は上が正)からピクセル(y は下が正)へ
        const float scale = c.scale_of( g.font, g.size );
        const glm::vec2 origin( pen + g.offset.x, baseline - g.offset.y );
        const auto to_pixels = [ & ]( float x, float y ) { return glm::vec2( origin.x + x * scale, origin.y - y * scale ); };
        const hb_glyph_extents_t& e = cached.extents;
        const float x0 = static_cast<float>( e.x_bearing );
        const float y0 = static_cast<float>( e.y_bearing );
        const float x1 = static_cast<float>( e.x_bearing + e.width );
        const float y1 = static_cast<float>( e.y_bearing + e.height );

        text_glyph& out_glyph = out.m_glyphs.emplace_back();
        out_glyph.bounds = { to_pixels( x0, y0 ), to_pixels( x1, y1 ) };
        out_glyph.em = glm::vec4( x0, y0, x1, y1 );
        out_glyph.data = cached.data;
        out_glyph.cluster = g.cluster;
        out_glyph.font = g.font;
        out_glyph.style = g.style;
        if( c.options.distance_field && cached.field != shader::invalid_index )
        {
            // 表の範囲(フォントの単位)を、字の四角と同じ式でピクセルにする
            out_glyph.field_bounds = { to_pixels( cached.field_em.x, cached.field_em.y ), to_pixels( cached.field_em.z, cached.field_em.w ) };
            out_glyph.field = cached.field;
            out_glyph.field_size = cached.field_width | ( cached.field_height << 16 );
        }
    }

    void text_system::impl::shape_all( const layout_context& c, shaped_text::data& out )
    {
        classify( c );
        out.glyphs.clear();
        out.paragraphs.clear();
        const std::size_t n = codepoints.size();
        out.glyphs.reserve( n );   // 字はおよそ文字の数(合字で減る)
        for( std::size_t paragraph = 0; paragraph <= n; )
        {
            std::size_t paragraph_end = paragraph;
            while( paragraph_end < n && codepoints[ paragraph_end ].value != U'\n' )
            {
                ++paragraph_end;
            }
            shaped_text::data::paragraph& p = out.paragraphs.emplace_back();
            p.first_glyph = static_cast<u32>( out.glyphs.size() );
            p.first_byte = paragraph < n ? codepoints[ paragraph ].byte : c.end_byte();
            p.end_byte = paragraph_end < n ? codepoints[ paragraph_end ].byte : c.end_byte();
            shape( c, paragraph, paragraph_end, out.glyphs );
            p.end_glyph = static_cast<u32>( out.glyphs.size() );
            paragraph = paragraph_end + 1;
        }
        ++shapings;
    }

    void text_system::layout( text_layout& out, std::string_view utf8, std::span<const font* const> fonts, const text_options& options )
    {
        layout( out, m_impl->scratch, utf8, fonts, options );
    }

    void text_system::layout( text_layout& out, shaped_text& shaping, std::string_view utf8, std::span<const font* const> fonts, const text_options& options )
    {
        out.clear();
        out.m_atlas = &m_atlas;
        if( fonts.empty() || !fonts[ 0 ] || utf8.size() >= std::numeric_limits<u32>::max() )
        {
            return;
        }
        impl& s = *m_impl;
        // 範囲のフォントを、渡した並びの後ろに(同じものは 1 つに)
        s.all_fonts.assign( fonts.begin(), fonts.end() );
        for( const text_span& span : options.spans )
        {
            for( const font* f : span.fonts )
            {
                if( f && std::ranges::find( s.all_fonts, f ) == s.all_fonts.end() )
                {
                    s.all_fonts.push_back( f );
                }
            }
        }
        impl::layout_context c{ .utf8 = utf8, .fonts = s.all_fonts, .base_font_count = static_cast<u32>( fonts.size() ), .options = options };
        c.size = std::max( options.size, 0.0f );
        c.line_height = std::max( options.line_height, 0.0f );
        c.wrap_width = options.max_width > 0.0f && options.wrap ? options.max_width : std::numeric_limits<float>::infinity();
        c.primary = fonts[ 0 ]->metrics();
        c.primary_em = static_cast<float>( c.primary.units_per_em );

        if( !shaping.m_data )
        {
            shaping.m_data = std::make_unique<shaped_text::data>();
        }
        shaped_text::data& d = *shaping.m_data;
        s.font_variants.clear();
        if( !d.matches( utf8, c.fonts, c.base_font_count, options, c.size ) )
        {
            d.assign( utf8, c.fonts, c.base_font_count, options, c.size );
            s.shape_all( c, d );
        }
        else
        {
            // HarfBuzz のフォントはフォントが持つ(覚えたものは使わず、今のフォントから引き直す)
            const shaped_glyph* previous = nullptr;
            for( shaped_glyph& g : d.glyphs )
            {
                if( !g.is_object() )
                {
                    g.hb = previous && previous->font == g.font && previous->variant == g.variant ? previous->hb : c.fonts[ g.font ]->internal().variant( g.variant );
                    previous = &g;
                }
            }
        }

        // 段落ごとに折り返す(字とキャレットの位置はおよそ字の数だけ)
        out.m_glyphs.reserve( d.glyphs.size() );
        out.m_stops.reserve( d.glyphs.size() + d.paragraphs.size() + 4 );
        impl::line_sink sink{ .out = out, .atlas = m_atlas, .c = c };
        for( const shaped_text::data::paragraph& p : d.paragraphs )
        {
            s.shaped = std::span<const shaped_glyph>( d.glyphs ).subspan( p.first_glyph, p.end_glyph - p.first_glyph );
            sink.out.m_min_content = std::max( sink.out.m_min_content, s.min_content() );
            const bool more = &p != &d.paragraphs.back();
            const bool full = options.max_lines != 0 && out.m_lines.size() >= options.max_lines;
            if( full )
            {
                continue;   // 行数の上限の後の段落は、最小の幅にだけ効く
            }
            const impl::line_span whole{ .first = 0, .last = s.shaped.size(), .first_byte = p.first_byte, .end_byte = p.end_byte };
            if( options.ellipsis && !options.wrap && options.max_width > 0.0f && s.measure_line( c, whole ).width > options.max_width + width_rounding )
            {
                s.truncate_line( sink, whole );
            }
            else
            {
                s.break_lines( sink, p.first_byte, p.end_byte, more );
            }
        }
        s.shaped = {};
        out.m_size = glm::vec2( sink.widest, sink.top );
    }
}
