#include "nui_source.h"

#include "ne/core/ascii.h"

#include <algorithm>

namespace ne::editor
{
    namespace
    {
        bool is_name_char( char c ) noexcept
        {
            return ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) || c == '-' || c == '_' || c == ':' || c == '.';
        }

        std::string decode( std::string_view s )
        {
            std::string out;
            for( std::size_t i = 0; i < s.size(); )
            {
                bool replaced = false;
                for( const auto& [ name, value ] : { std::pair{ std::string_view( "&#10;" ), '\n' }, std::pair{ std::string_view( "&lt;" ), '<' },
                                                     std::pair{ std::string_view( "&gt;" ), '>' }, std::pair{ std::string_view( "&amp;" ), '&' },
                                                     std::pair{ std::string_view( "&quot;" ), '"' }, std::pair{ std::string_view( "&apos;" ), '\'' } } )
                {
                    if( s.substr( i ).starts_with( name ) )
                    {
                        out.push_back( value );
                        i += name.size();
                        replaced = true;
                        break;
                    }
                }
                if( !replaced )
                {
                    out.push_back( s[ i++ ] );
                }
            }
            return out;
        }

        bool has_content( std::string_view s ) noexcept
        {
            return std::ranges::any_of( s, []( char c ) { return !ascii::is_space( c ); } );
        }

        struct parser
        {
            std::string_view text;
            nui_source& out;
            std::size_t i = 0;
            u32 line = 1;
            std::vector<u32> open;
            bool in_template = false;

            void advance( std::size_t count = 1 )
            {
                for( std::size_t k = 0; k < count && i < text.size(); ++k )
                {
                    line += text[ i ] == '\n' ? 1u : 0u;
                    ++i;
                }
            }

            void skip_spaces()
            {
                while( i < text.size() && ascii::is_space( text[ i ] ) )
                {
                    advance();
                }
            }

            u32 add( nui_element e )
            {
                const u32 index = static_cast<u32>( out.elements.size() );
                e.in_template = in_template;
                if( in_template && !out.templates.empty() )
                {
                    e.template_index = static_cast<u32>( out.templates.size() - 1 );
                }
                if( !open.empty() )
                {
                    e.parent = open.back();
                    out.elements[ open.back() ].children.push_back( index );
                }
                else if( !in_template )
                {
                    out.roots.push_back( index );
                }
                else if( !out.templates.empty() )
                {
                    out.templates.back().roots.push_back( index );
                }
                out.elements.push_back( std::move( e ) );
                return index;
            }

            // box の中に直接書いた文字
            void loose_text( std::size_t from, std::size_t to, u32 at )
            {
                if( open.empty() || !has_content( text.substr( from, to - from ) ) )
                {
                    return;
                }
                while( from < to && ascii::is_space( text[ from ] ) )
                {
                    at += text[ from ] == '\n' ? 1u : 0u;
                    ++from;
                }
                while( to > from && ascii::is_space( text[ to - 1 ] ) )
                {
                    --to;
                }
                nui_element e;
                e.tag = "text";
                e.loose_text = true;
                e.begin = e.open_end = static_cast<u32>( from );
                e.close_begin = e.end = static_cast<u32>( to );
                e.line = at;
                add( std::move( e ) );
            }

            bool attributes( nui_element& e )
            {
                while( true )
                {
                    skip_spaces();
                    if( i >= text.size() )
                    {
                        return false;
                    }
                    if( text[ i ] == '>' )
                    {
                        advance();
                        return true;
                    }
                    if( text.substr( i, 2 ) == "/>" )
                    {
                        advance( 2 );
                        e.self_closing = true;
                        return true;
                    }
                    nui_attribute a;
                    a.begin = static_cast<u32>( i );
                    while( i < text.size() && is_name_char( text[ i ] ) )
                    {
                        advance();
                    }
                    a.name = std::string( text.substr( a.begin, i - a.begin ) );
                    if( a.name.empty() )
                    {
                        advance();
                        continue;
                    }
                    skip_spaces();
                    a.value_begin = a.value_end = static_cast<u32>( i );
                    if( i < text.size() && text[ i ] == '=' )
                    {
                        advance();
                        skip_spaces();
                        if( i < text.size() && ( text[ i ] == '"' || text[ i ] == '\'' ) )
                        {
                            const char quote = text[ i ];
                            advance();
                            a.value_begin = static_cast<u32>( i );
                            while( i < text.size() && text[ i ] != quote )
                            {
                                advance();
                            }
                            a.value_end = static_cast<u32>( i );
                            advance();
                        }
                        else
                        {
                            a.value_begin = static_cast<u32>( i );
                            while( i < text.size() && !ascii::is_space( text[ i ] ) && text[ i ] != '>' && text.substr( i, 2 ) != "/>" )
                            {
                                advance();
                            }
                            a.value_end = static_cast<u32>( i );
                        }
                    }
                    a.end = static_cast<u32>( i );
                    a.value = decode( text.substr( a.value_begin, a.value_end - a.value_begin ) );
                    e.attributes.push_back( std::move( a ) );
                }
            }

            void close_tag()
            {
                const std::size_t begin = i;
                advance( 2 );
                const std::size_t name_start = i;
                while( i < text.size() && is_name_char( text[ i ] ) )
                {
                    advance();
                }
                const std::string_view tag = text.substr( name_start, i - name_start );
                const std::size_t gt = text.find( '>', i );
                advance( ( gt == std::string_view::npos ? text.size() : gt + 1 ) - i );
                if( tag == "template" && open.empty() )
                {
                    if( in_template && !out.templates.empty() )
                    {
                        out.templates.back().close_begin = static_cast<u32>( begin );
                    }
                    in_template = false;
                    return;
                }
                for( std::size_t k = open.size(); k-- > 0; )
                {
                    if( out.elements[ open[ k ] ].tag == tag )
                    {
                        for( std::size_t j = k; j < open.size(); ++j )   // 間の閉じていない要素もここで閉じる
                        {
                            out.elements[ open[ j ] ].close_begin = static_cast<u32>( begin );
                            out.elements[ open[ j ] ].end = static_cast<u32>( i );
                        }
                        open.resize( k );
                        return;
                    }
                }
            }

            void open_tag()
            {
                nui_element e;
                e.begin = static_cast<u32>( i );
                e.line = line;
                advance();
                const std::size_t name_start = i;
                while( i < text.size() && is_name_char( text[ i ] ) )
                {
                    advance();
                }
                e.tag = std::string( text.substr( name_start, i - name_start ) );
                if( !attributes( e ) || e.tag.empty() )
                {
                    return;
                }
                e.open_end = static_cast<u32>( i );
                e.close_begin = e.end = e.open_end;
                if( e.tag == "stylesheet" )
                {
                    return;
                }
                if( e.tag == "template" )
                {
                    in_template = !e.self_closing && open.empty();
                    if( in_template )
                    {
                        const nui_attribute* name = e.attribute( "name" );
                        out.templates.push_back(
                            { .name = name != nullptr ? name->value : std::string(), .line = e.line, .open_end = e.open_end, .close_begin = e.open_end } );
                    }
                    return;
                }
                e.content = ui::markup_content_of( e.tag, open.empty() ? std::string_view() : std::string_view( out.elements[ open.back() ].tag ) );
                if( e.raw_content() && !e.self_closing )
                {
                    const std::size_t close = text.find( "</" + e.tag, i );
                    const std::size_t stop = close == std::string_view::npos ? text.size() : close;
                    e.close_begin = static_cast<u32>( stop );
                    advance( stop - i );
                    const std::size_t gt = text.find( '>', i );
                    advance( ( gt == std::string_view::npos ? text.size() : gt + 1 ) - i );
                    e.end = static_cast<u32>( i );
                    add( std::move( e ) );
                    return;
                }
                const bool stays_open = !e.self_closing;
                const u32 index = add( std::move( e ) );
                if( stays_open )
                {
                    open.push_back( index );
                }
            }

            void run()
            {
                std::size_t text_start = 0;
                u32 text_line = 1;
                while( i < text.size() )
                {
                    if( text[ i ] != '<' )
                    {
                        advance();
                        continue;
                    }
                    loose_text( text_start, i, text_line );
                    if( text.substr( i, 4 ) == "<!--" )
                    {
                        const std::size_t end = text.find( "-->", i + 4 );
                        advance( ( end == std::string_view::npos ? text.size() : end + 3 ) - i );
                    }
                    else if( text.substr( i, 2 ) == "</" )
                    {
                        close_tag();
                    }
                    else
                    {
                        open_tag();
                    }
                    text_start = i;
                    text_line = line;
                }
                loose_text( text_start, text.size(), text_line );
            }
        };

        std::size_t line_start( std::string_view text, std::size_t pos ) noexcept
        {
            while( pos > 0 && text[ pos - 1 ] != '\n' )
            {
                --pos;
            }
            return pos;
        }

        // pos の前が行の始まりから空白だけ
        bool own_line( std::string_view text, std::size_t pos ) noexcept
        {
            for( std::size_t k = line_start( text, pos ); k < pos; ++k )
            {
                if( text[ k ] != ' ' && text[ k ] != '\t' )
                {
                    return false;
                }
            }
            return true;
        }

        std::string indent_of( std::string_view text, std::size_t pos )
        {
            const std::size_t from = line_start( text, pos );
            std::size_t to = from;
            while( to < text.size() && ( text[ to ] == ' ' || text[ to ] == '\t' ) )
            {
                ++to;
            }
            return std::string( text.substr( from, to - from ) );
        }

        // 2 行目からの字下げを付け替える(先頭の from を取り、to を付ける)
        std::string reindent( std::string_view snippet, std::string_view from, std::string_view to )
        {
            std::string out;
            std::size_t k = 0;
            bool first = true;
            while( k <= snippet.size() )
            {
                const std::size_t nl = snippet.find( '\n', k );
                std::string_view row = snippet.substr( k, nl == std::string_view::npos ? std::string_view::npos : nl - k );
                if( !first )
                {
                    out += '\n';
                    if( row.starts_with( from ) )
                    {
                        row.remove_prefix( from.size() );
                    }
                    if( !row.empty() )
                    {
                        out += to;
                    }
                }
                out += row;
                first = false;
                if( nl == std::string_view::npos )
                {
                    break;
                }
                k = nl + 1;
            }
            return out;
        }

        // 字下げ 1 段(親と子の行から。分からなければ空白 2 つ)
        std::string indent_unit( std::string_view text, const nui_source& source )
        {
            for( const nui_element& e : source.elements )
            {
                if( !e.parent || !own_line( text, e.begin ) || !own_line( text, source.elements[ *e.parent ].begin ) )
                {
                    continue;
                }
                const std::string child = indent_of( text, e.begin );
                const std::string parent = indent_of( text, source.elements[ *e.parent ].begin );
                if( child.size() > parent.size() && child.starts_with( parent ) )
                {
                    return child.substr( parent.size() );
                }
            }
            return "  ";
        }

        std::string replace( std::string_view text, std::size_t from, std::size_t to, std::string_view with )
        {
            std::string out( text.substr( 0, from ) );
            out += with;
            out += text.substr( to );
            return out;
        }

        // 要素の文字(2 行目からの字下げは外したもの)
        std::string snippet_of( std::string_view text, const nui_element& e )
        {
            const std::string_view raw = text.substr( e.begin, e.end - e.begin );
            return own_line( text, e.begin ) ? reindent( raw, indent_of( text, e.begin ), "" ) : std::string( raw );
        }
    }

    const nui_attribute* nui_element::attribute( std::string_view name ) const noexcept
    {
        for( const nui_attribute& a : attributes )
        {
            if( a.name == name )
            {
                return &a;
            }
        }
        return nullptr;
    }

    bool nui_element::container() const noexcept
    {
        return !loose_text && content == ui::markup_content::elements;
    }

    nui_source nui_source::parse( std::string_view text )
    {
        nui_source out;
        parser{ .text = text, .out = out }.run();
        return out;
    }

    u32 nui_source::subtree_size( u32 element ) const noexcept
    {
        u32 count = 1;
        for( const u32 child : elements[ element ].children )
        {
            count += subtree_size( child );
        }
        return count;
    }

    bool nui_source::contains( u32 ancestor, u32 element ) const noexcept
    {
        return element >= ancestor && element < ancestor + subtree_size( ancestor );
    }

    std::span<const u32> nui_source::siblings( std::optional<u32> parent, std::optional<u32> in_template ) const noexcept
    {
        if( parent )
        {
            return elements[ *parent ].children;
        }
        if( in_template && *in_template < templates.size() )
        {
            return templates[ *in_template ].roots;
        }
        return roots;
    }

    nui_place nui_source::place_of( u32 element ) const noexcept
    {
        const nui_element& e = elements[ element ];
        nui_place place{ .parent = e.parent, .in_template = e.parent ? std::nullopt : e.template_index };
        const std::span<const u32> list = siblings( place );
        place.index = static_cast<u32>( std::ranges::find( list, element ) - list.begin() );
        return place;
    }

    const nui_template* nui_source::template_of( u32 element ) const noexcept
    {
        if( element >= elements.size() || !elements[ element ].template_index || *elements[ element ].template_index >= templates.size() )
        {
            return nullptr;
        }
        return &templates[ *elements[ element ].template_index ];
    }

    std::string nui_escape_attribute( std::string_view value )
    {
        std::string out;
        for( const char c : value )
        {
            switch( c )
            {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            default: out.push_back( c ); break;
            }
        }
        return out;
    }

    std::string nui_escape_text( std::string_view value )
    {
        std::string out;
        for( const char c : value )
        {
            switch( c )
            {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            default: out.push_back( c ); break;
            }
        }
        return out;
    }

    std::string nui_set_attribute( std::string_view text, const nui_element& element, std::string_view name, std::string_view value )
    {
        if( element.loose_text )
        {
            return std::string( text );
        }
        const std::string written = std::string( name ) + "=\"" + nui_escape_attribute( value ) + "\"";
        if( const nui_attribute* a = element.attribute( name ) )
        {
            if( value.empty() )   // 前の空白ごと消す
            {
                std::size_t from = a->begin;
                while( from > element.begin && ascii::is_space( text[ from - 1 ] ) )
                {
                    --from;
                }
                return replace( text, from, a->end, "" );
            }
            return replace( text, a->begin, a->end, written );
        }
        if( value.empty() )
        {
            return std::string( text );
        }
        // 開きタグの最後(> か /> の前の空白の前)
        std::size_t at = element.open_end - ( element.self_closing ? 2u : 1u );
        while( at > element.begin && ascii::is_space( text[ at - 1 ] ) )
        {
            --at;
        }
        return replace( text, at, at, " " + written );
    }

    std::string nui_set_text( std::string_view text, const nui_element& element, std::string_view value )
    {
        const std::string content = element.tag == "rich" ? std::string( value ) : nui_escape_text( value );
        if( element.loose_text )
        {
            return replace( text, element.begin, element.end, content );
        }
        if( !element.raw_content() )
        {
            return std::string( text );
        }
        if( element.self_closing )   // <text …/> → <text …>文字</text>
        {
            std::size_t at = element.open_end - 2;
            while( at > element.begin && ascii::is_space( text[ at - 1 ] ) )
            {
                --at;
            }
            return replace( text, at, element.open_end, ">" + content + "</" + element.tag + ">" );
        }
        return replace( text, element.open_end, element.close_begin, content );
    }

    std::string nui_remove( std::string_view text, const nui_element& element )
    {
        std::size_t from = element.begin;
        std::size_t to = element.end;
        std::size_t after = to;
        while( after < text.size() && ( text[ after ] == ' ' || text[ after ] == '\t' || text[ after ] == '\r' ) )
        {
            ++after;
        }
        if( own_line( text, from ) && ( after == text.size() || text[ after ] == '\n' ) )
        {
            from = line_start( text, from );
            to = after < text.size() ? after + 1 : after;
        }
        return replace( text, from, to, "" );
    }

    std::string nui_insert( std::string_view text, const nui_source& source, const nui_place& place, std::string_view snippet )
    {
        const std::span<const u32> list = source.siblings( place );
        if( place.index < list.size() )
        {
            const nui_element& next = source.elements[ list[ place.index ] ];
            if( own_line( text, next.begin ) )
            {
                const std::string indent = indent_of( text, next.begin );
                return replace( text, line_start( text, next.begin ), line_start( text, next.begin ), indent + reindent( snippet, "", indent ) + "\n" );
            }
            return replace( text, next.begin, next.begin, std::string( snippet ) );
        }
        if( !list.empty() )
        {
            const nui_element& last = source.elements[ list.back() ];
            if( own_line( text, last.begin ) )
            {
                const std::string indent = indent_of( text, last.begin );
                return replace( text, last.end, last.end, "\n" + indent + reindent( snippet, "", indent ) );
            }
            return replace( text, last.end, last.end, std::string( snippet ) );
        }
        if( !place.parent && place.in_template && *place.in_template < source.templates.size() )   // 空のテンプレート
        {
            const nui_template& t = source.templates[ *place.in_template ];
            const std::size_t tag = text.rfind( '<', t.open_end );
            const std::string outer = tag != std::string_view::npos && own_line( text, tag ) ? indent_of( text, tag ) : std::string();
            const std::string inner = outer + indent_unit( text, source );
            return replace( text, t.open_end, t.close_begin, "\n" + inner + reindent( snippet, "", inner ) + "\n" + outer );
        }
        if( !place.parent )
        {
            std::string out( text );
            if( !out.empty() && out.back() != '\n' )
            {
                out += '\n';
            }
            out += reindent( snippet, "", "" ) + "\n";
            return out;
        }
        const nui_element& p = source.elements[ *place.parent ];
        const std::string outer = own_line( text, p.begin ) ? indent_of( text, p.begin ) : std::string();
        const std::string inner = outer + indent_unit( text, source );
        const std::string body = "\n" + inner + reindent( snippet, "", inner ) + "\n" + outer;
        if( p.self_closing )   // <box …/> → <box …>…</box>
        {
            std::size_t at = p.open_end - 2;
            while( at > p.begin && ascii::is_space( text[ at - 1 ] ) )
            {
                --at;
            }
            return replace( text, at, p.open_end, ">" + body + "</" + p.tag + ">" );
        }
        return replace( text, p.open_end, p.close_begin, body );
    }

    nui_place nui_move_target( const nui_source& source, u32 element, const nui_place& to )
    {
        // 外した後の番号に直す(足すのは親の後なので、親の番号は足しても変わらない)
        nui_place out = to;
        if( out.parent )
        {
            out.in_template.reset();
            if( *out.parent > element )
            {
                *out.parent -= source.subtree_size( element );
            }
        }
        const nui_place from = source.place_of( element );
        if( from.parent == out.parent && ( out.parent || from.in_template == out.in_template ) && from.index < to.index )
        {
            --out.index;
        }
        return out;
    }

    std::string nui_move( std::string_view text, const nui_source& source, u32 element, const nui_place& to )
    {
        if( to.parent && source.contains( element, *to.parent ) )
        {
            return std::string( text );
        }
        const nui_element& e = source.elements[ element ];
        const std::string snippet = snippet_of( text, e );
        const nui_place target = nui_move_target( source, element, to );
        const std::string removed = nui_remove( text, e );
        return nui_insert( removed, nui_source::parse( removed ), target, snippet );
    }

    std::string nui_duplicate( std::string_view text, const nui_source& source, u32 element )
    {
        // コピーの id を消す(後ろから。前の位置がずれない)
        std::string copy = snippet_of( text, source.elements[ element ] );
        const nui_source parsed = nui_source::parse( copy );
        for( std::size_t k = parsed.elements.size(); k-- > 0; )
        {
            if( parsed.elements[ k ].attribute( "id" ) != nullptr )
            {
                copy = nui_set_attribute( copy, parsed.elements[ k ], "id", "" );
            }
        }
        nui_place after = source.place_of( element );
        ++after.index;
        return nui_insert( text, source, after, copy );
    }

    std::string nui_snippet( std::string_view text, const nui_element& element ) { return snippet_of( text, element ); }

    std::optional<std::string> nui_paste_snippet( std::string_view clip, const nui_source& into )
    {
        const nui_source parsed = nui_source::parse( clip );
        if( parsed.roots.size() != 1 || std::ranges::any_of( parsed.elements, &nui_element::in_template ) )
        {
            return std::nullopt;
        }
        const nui_element& root = parsed.elements[ parsed.roots.front() ];
        const auto blank = []( std::string_view part ) {
            return std::ranges::all_of( part, []( char c ) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; } );
        };
        if( !blank( clip.substr( 0, root.begin ) ) || !blank( clip.substr( root.end ) ) )
        {
            return std::nullopt;   // ほかの要素・文字・<stylesheet> がある
        }
        std::string snippet( clip.substr( root.begin, root.end - root.begin ) );
        const nui_source own = nui_source::parse( snippet );
        for( std::size_t k = own.elements.size(); k-- > 0; )   // 後ろから(前の位置がずれない)
        {
            const nui_attribute* id = own.elements[ k ].attribute( "id" );
            const bool taken = id != nullptr && std::ranges::any_of( into.elements, [ & ]( const nui_element& e ) {
                const nui_attribute* other = e.attribute( "id" );
                return other != nullptr && other->value == id->value;
            } );
            if( taken )
            {
                snippet = nui_set_attribute( snippet, own.elements[ k ], "id", "" );
            }
        }
        return snippet;
    }
}
