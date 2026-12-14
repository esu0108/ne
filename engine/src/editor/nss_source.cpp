#include "nss_source.h"

#include <span>

#include <algorithm>
#include <cctype>

namespace ne::editor
{
    namespace
    {
        bool space( char c ) noexcept { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

        // コメントを同じ長さの空白にした文字列(位置を変えない。改行は残す)。unclosed には終わらないコメントがあったか
        std::string without_comments( std::string_view text, bool* unclosed = nullptr )
        {
            std::string out( text );
            bool open = false;
            for( std::size_t i = 0; i + 1 < out.size(); ++i )
            {
                if( out[ i ] == '/' && out[ i + 1 ] == '*' )
                {
                    const std::size_t end = out.find( "*/", i + 2 );
                    open = open || end == std::string::npos;
                    const std::size_t stop = end == std::string::npos ? out.size() : end + 2;
                    for( std::size_t k = i; k < stop; ++k )
                    {
                        out[ k ] = out[ k ] == '\n' ? '\n' : ' ';
                    }
                    i = stop - 1;
                }
                else if( out[ i ] == '/' && out[ i + 1 ] == '/' && ( i == 0 || out[ i - 1 ] != ':' ) )   // url://… は無いが念のため
                {
                    for( ; i < out.size() && out[ i ] != '\n'; ++i )
                    {
                        out[ i ] = ' ';
                    }
                    open = open || i == out.size();
                }
            }
            if( unclosed != nullptr )
            {
                *unclosed = open;
            }
            return out;
        }

        std::size_t trim_begin( std::string_view s, std::size_t from, std::size_t to ) noexcept
        {
            while( from < to && space( s[ from ] ) )
            {
                ++from;
            }
            return from;
        }

        std::size_t trim_end( std::string_view s, std::size_t from, std::size_t to ) noexcept
        {
            while( to > from && space( s[ to - 1 ] ) )
            {
                --to;
            }
            return to;
        }

        u32 count_lines( std::string_view text ) noexcept { return static_cast<u32>( std::ranges::count( text, '\n' ) ); }

        // 位置の行(前から順に聞くと、数えるのは全体で 1 回。戻ってもよい)
        class line_counter
        {
        public:
            explicit line_counter( std::string_view text, u32 first_line = 1 ) noexcept : m_text( text ), m_line( first_line ) {}

            u32 at( std::size_t position ) noexcept
            {
                position = std::min( position, m_text.size() );
                if( position >= m_at )
                {
                    m_line += count_lines( m_text.substr( m_at, position - m_at ) );
                }
                else
                {
                    m_line -= count_lines( m_text.substr( position, m_at - position ) );
                }
                m_at = position;
                return m_line;
            }

        private:
            std::string_view m_text;
            std::size_t m_at = 0;
            u32 m_line;
        };

        // 行の字下げ(規則の中の最初の宣言のもの。無ければ 4 つの空白)
        std::string indent_of( std::string_view text, const nss_rule& rule )
        {
            if( rule.declarations.empty() )
            {
                return "    ";
            }
            const std::size_t at = rule.declarations.front().begin;
            std::size_t start = at;
            while( start > 0 && ( text[ start - 1 ] == ' ' || text[ start - 1 ] == '\t' ) )
            {
                --start;
            }
            return start > 0 && text[ start - 1 ] == '\n' ? std::string( text.substr( start, at - start ) ) : std::string();
        }
    }

    std::vector<std::string> nss_rule::selectors() const
    {
        std::vector<std::string> out;
        std::size_t from = 0;
        while( from <= selector.size() )
        {
            const std::size_t comma = std::min( selector.find( ',', from ), selector.size() );
            const std::size_t b = trim_begin( selector, from, comma );
            const std::size_t e = trim_end( selector, b, comma );
            if( e > b )
            {
                out.emplace_back( selector.substr( b, e - b ) );
            }
            from = comma + 1;
        }
        return out;
    }

    namespace
    {
        // 宣言(名前: 値;)を text の begin〜end から読む。位置は offset を足したもの(text が全体の一部のとき)
        std::vector<nss_declaration> read_declarations( std::string_view text, std::size_t begin, std::size_t end, line_counter& lines, std::size_t offset = 0 )
        {
            std::vector<nss_declaration> out;
            std::size_t d = begin;
            while( d < end )
            {
                const std::size_t b = trim_begin( text, d, end );
                if( b >= end )
                {
                    break;
                }
                const std::size_t semi = std::min( text.find( ';', b ), end );
                const std::size_t colon = text.find( ':', b );
                if( colon != std::string_view::npos && colon < semi )
                {
                    nss_declaration decl;
                    decl.begin = static_cast<u32>( offset + b );
                    decl.name = std::string( text.substr( b, trim_end( text, b, colon ) - b ) );
                    const std::size_t vb = trim_begin( text, colon + 1, semi );
                    const std::size_t ve = trim_end( text, vb, semi );
                    decl.value_begin = static_cast<u32>( offset + vb );
                    decl.value_end = static_cast<u32>( offset + ve );
                    decl.value = std::string( text.substr( vb, ve - vb ) );
                    decl.end = static_cast<u32>( offset + ( semi < end ? semi + 1 : ve ) );
                    decl.line = lines.at( b );
                    out.push_back( std::move( decl ) );
                }
                d = semi + 1;
            }
            return out;
        }

        const nss_declaration* last_named( std::span<const nss_declaration> declarations, std::string_view property ) noexcept
        {
            for( std::size_t k = declarations.size(); k-- > 0; )
            {
                if( declarations[ k ].name == property )
                {
                    return &declarations[ k ];
                }
            }
            return nullptr;
        }
    }

    nss_source nss_source::parse( std::string_view original )
    {
        const std::string clean = without_comments( original );
        const std::string_view text = clean;
        nss_source out;
        line_counter lines( text );
        std::size_t at = 0;
        while( true )
        {
            at = trim_begin( text, at, text.size() );
            if( at >= text.size() )
            {
                break;
            }
            if( text[ at ] == '$' )
            {
                // 変数: $名前: 値;
                const std::size_t colon = text.find( ':', at );
                const std::size_t semi = text.find( ';', at );
                if( colon == std::string_view::npos || semi == std::string_view::npos || colon > semi )
                {
                    break;
                }
                const std::size_t vb = trim_begin( text, colon + 1, semi );
                out.variables.push_back( { std::string( text.substr( at + 1, trim_end( text, at + 1, colon ) - at - 1 ) ),
                                           std::string( text.substr( vb, trim_end( text, vb, semi ) - vb ) ) } );
                at = semi + 1;
                continue;
            }
            const std::size_t open = text.find( '{', at );
            if( open == std::string_view::npos )
            {
                break;
            }
            if( text[ at ] == '@' )
            {
                // @keyframes など: 対になる } まで飛ばす
                int depth = 0;
                std::size_t i = open;
                for( ; i < text.size(); ++i )
                {
                    depth += text[ i ] == '{' ? 1 : text[ i ] == '}' ? -1 : 0;
                    if( depth == 0 )
                    {
                        break;
                    }
                }
                at = i + 1;
                continue;
            }
            const std::size_t close = std::min( text.find( '}', open ), text.size() );
            nss_rule rule;
            rule.selector_begin = static_cast<u32>( at );
            rule.selector = std::string( text.substr( at, trim_end( text, at, open ) - at ) );
            rule.open = static_cast<u32>( open );
            rule.close = static_cast<u32>( close );
            rule.line = lines.at( at );
            rule.declarations = read_declarations( text, open + 1, close, lines );
            out.rules.push_back( std::move( rule ) );
            at = close + 1;
        }
        return out;
    }

    bool nss_source::update( std::string_view before, std::string_view after )
    {
        // 変えた所: before の [first, before_end) が after の [first, after_end) になった
        std::size_t first = 0;
        const std::size_t shorter = std::min( before.size(), after.size() );
        while( first < shorter && before[ first ] == after[ first ] )
        {
            ++first;
        }
        std::size_t same_tail = 0;
        while( same_tail < shorter - first && before[ before.size() - 1 - same_tail ] == after[ after.size() - 1 - same_tail ] )
        {
            ++same_tail;
        }
        const std::size_t before_end = before.size() - same_tail;
        const std::size_t after_end = after.size() - same_tail;
        if( first == before_end && first == after_end )
        {
            return true;   // 同じ
        }
        // 変えた所を { } の中に含む規則(} の手前まで)
        const auto rule = std::ranges::find_if( rules, [ & ]( const nss_rule& r ) { return r.open < first && before_end <= r.close; } );
        if( rule == rules.end() || rule->close >= before.size() )
        {
            *this = parse( after );
            return false;
        }
        const std::ptrdiff_t delta = static_cast<std::ptrdiff_t>( after_end ) - static_cast<std::ptrdiff_t>( before_end );
        const std::size_t body_begin = rule->open + 1;
        const std::size_t body_end = static_cast<std::size_t>( static_cast<std::ptrdiff_t>( rule->close ) + delta );
        // 中身にコメントの外の } が出来た・終わらないコメント(後ろの } を隠す)なら区切りが変わる
        bool unclosed = false;
        const std::string body = without_comments( after.substr( body_begin, body_end - body_begin ), &unclosed );
        if( unclosed || body.find( '}' ) != std::string::npos )
        {
            *this = parse( after );
            return false;
        }
        line_counter lines( body, rule->line + count_lines( after.substr( rule->selector_begin, body_begin - rule->selector_begin ) ) );
        rule->declarations = read_declarations( body, 0, body.size(), lines, body_begin );
        rule->close = static_cast<u32>( body_end );
        // 後ろの規則をずらす
        const i64 line_delta = static_cast<i64>( count_lines( after.substr( first, after_end - first ) ) ) -
                               static_cast<i64>( count_lines( before.substr( first, before_end - first ) ) );
        const auto shift = [ & ]( u32& position ) { position = static_cast<u32>( static_cast<i64>( position ) + delta ); };
        const auto shift_line = [ & ]( u32& line ) { line = static_cast<u32>( static_cast<i64>( line ) + line_delta ); };
        for( auto r = rule + 1; r != rules.end(); ++r )
        {
            shift( r->selector_begin );
            shift( r->open );
            shift( r->close );
            shift_line( r->line );
            for( nss_declaration& d : r->declarations )
            {
                shift( d.begin );
                shift( d.value_begin );
                shift( d.value_end );
                shift( d.end );
                shift_line( d.line );
            }
        }
        return true;
    }

    std::string nss_source::expand( std::string_view value ) const
    {
        std::string out( value );
        for( auto it = variables.rbegin(); it != variables.rend(); ++it )
        {
            const std::string key = "$" + it->name;
            std::size_t at = out.find( key );
            while( at != std::string::npos )
            {
                const std::size_t after = at + key.size();
                const bool word = after < out.size() && ( std::isalnum( static_cast<unsigned char>( out[ after ] ) ) || out[ after ] == '-' || out[ after ] == '_' );
                if( word )
                {
                    at = out.find( key, at + 1 );   // 別の長い名前の一部: 置き換えずに次へ
                    continue;
                }
                out.replace( at, key.size(), it->value );
                at = out.find( key, at + it->value.size() );   // 入れた値の中は探さない
            }
        }
        return out;
    }

    std::string nss_set_value( std::string_view text, const nss_declaration& declaration, std::string_view value )
    {
        std::string out( text.substr( 0, declaration.value_begin ) );
        out += value;
        out += text.substr( declaration.value_end );
        return out;
    }

    std::string nss_set_selector( std::string_view text, const nss_rule& rule, std::string_view selector )
    {
        const std::size_t end = trim_end( text, rule.selector_begin, rule.open );
        std::string out( text.substr( 0, rule.selector_begin ) );
        out += selector;
        out += text.substr( end );
        return out;
    }

    std::string nss_add_declaration( std::string_view text, const nss_rule& rule, std::string_view name, std::string_view value )
    {
        const std::string indent = indent_of( text, rule );
        const bool multiline = text.substr( rule.open, rule.close - rule.open ).find( '\n' ) != std::string_view::npos;
        if( rule.declarations.empty() && !multiline )
        {
            // { } の中を置き換える
            std::string out( text.substr( 0, rule.open + 1 ) );
            out += " " + std::string( name ) + ": " + std::string( value ) + "; ";
            out += text.substr( rule.close );
            return out;
        }
        // 最後の宣言の後(無ければ { の後)。; が無ければ足す
        std::size_t at = rule.declarations.empty() ? rule.open + 1 : rule.declarations.back().end;
        std::string insert;
        if( !rule.declarations.empty() && text[ rule.declarations.back().end - 1 ] != ';' )
        {
            insert += ";";
        }
        insert += multiline ? "\n" + indent : " ";
        insert += std::string( name ) + ": " + std::string( value ) + ";";
        std::string out( text.substr( 0, at ) );
        out += insert;
        out += text.substr( at );
        return out;
    }

    std::string nss_remove_declaration( std::string_view text, const nss_declaration& declaration )
    {
        // 行にこの宣言だけなら行ごと消す
        std::size_t begin = declaration.begin;
        std::size_t end = declaration.end;
        std::size_t line_begin = begin;
        while( line_begin > 0 && ( text[ line_begin - 1 ] == ' ' || text[ line_begin - 1 ] == '\t' ) )
        {
            --line_begin;
        }
        std::size_t line_end = end;
        while( line_end < text.size() && ( text[ line_end ] == ' ' || text[ line_end ] == '\t' || text[ line_end ] == '\r' ) )
        {
            ++line_end;
        }
        if( ( line_begin == 0 || text[ line_begin - 1 ] == '\n' ) && line_end < text.size() && text[ line_end ] == '\n' )
        {
            begin = line_begin;
            end = line_end + 1;
        }
        else
        {
            while( end < text.size() && text[ end ] == ' ' )
            {
                ++end;
            }
        }
        std::string out( text.substr( 0, begin ) );
        out += text.substr( end );
        return out;
    }

    std::string nss_add_rule( std::string_view text, std::string_view selector )
    {
        std::string out( text );
        if( !out.empty() && out.back() != '\n' )
        {
            out += "\n";
        }
        out += std::string( selector ) + " { }\n";
        return out;
    }

    std::string nss_remove_rule( std::string_view text, const nss_rule& rule )
    {
        std::size_t end = std::min<std::size_t>( rule.close + 1, text.size() );
        if( end < text.size() && text[ end ] == '\n' )
        {
            ++end;
        }
        std::string out( text.substr( 0, rule.selector_begin ) );
        out += text.substr( end );
        return out;
    }

    std::string nss_set_property( std::string_view text, const nss_rule& rule, std::string_view property, std::string_view value )
    {
        if( const nss_declaration* d = last_named( rule.declarations, property ) )
        {
            return nss_set_value( text, *d, value );
        }
        return nss_add_declaration( text, rule, property, value );
    }

    std::vector<nss_declaration> nss_style_declarations( std::string_view style )
    {
        line_counter lines( style );
        return read_declarations( style, 0, style.size(), lines );
    }

    std::string nss_style_set_property( std::string_view style, std::string_view property, std::string_view value )
    {
        const std::vector<nss_declaration> declarations = nss_style_declarations( style );
        if( const nss_declaration* d = last_named( declarations, property ) )
        {
            return nss_set_value( style, *d, value );
        }
        std::string out( style.substr( 0, trim_end( style, 0, style.size() ) ) );
        if( !out.empty() && out.back() != ';' )
        {
            out += ';';
        }
        out += ( out.empty() ? "" : " " ) + std::string( property ) + ": " + std::string( value ) + ";";
        return out;
    }
}
