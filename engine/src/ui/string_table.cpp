#include "ne/ui/string_table.h"

#include "ne/core/key_value.h"
#include "ne/core/language.h"

#include <algorithm>
#include <format>

namespace ne::ui
{
    namespace
    {
        std::string normalized( std::string_view language )
        {
            const std::vector<std::string> tags = language_fallbacks( language );
            return tags.empty() ? std::string() : tags.front();
        }


        bool key_char( char c ) noexcept
        {
            return ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) || c == '.' || c == '_' || c == '-';
        }
    }

    namespace
    {
        // text[ at ] が { のとき: {名前} の名前と、} の後の位置(閉じていなければ無し)
        struct brace
        {
            std::string_view name;
            std::size_t end = 0;
        };
        std::optional<brace> brace_at( std::string_view text, std::size_t at ) noexcept
        {
            const std::size_t close = text.find( '}', at + 1 );
            if( close == std::string_view::npos )
            {
                return std::nullopt;
            }
            return brace{ text.substr( at + 1, close - at - 1 ), close + 1 };
        }
    }

    std::string format_string( std::string_view text, std::span<const string_arg> args )
    {
        std::string out;
        out.reserve( text.size() );
        for( std::size_t i = 0; i < text.size(); )
        {
            const char c = text[ i ];
            if( ( c == '{' || c == '}' ) && i + 1 < text.size() && text[ i + 1 ] == c )   // {{ }}
            {
                out += c;
                i += 2;
                continue;
            }
            if( c == '{' )
            {
                if( const std::optional<brace> b = brace_at( text, i ) )
                {
                    const auto arg = std::ranges::find( args, b->name, &string_arg::name );
                    out += arg != args.end() ? std::string_view( arg->value ) : text.substr( i, b->end - i );
                    i = b->end;
                    continue;
                }
            }
            out += c;
            ++i;
        }
        return out;
    }

    std::string describe( const placeholder_error& e )
    {
        switch( e.what )
        {
        case placeholder_error::kind::unclosed: return "閉じていない {";
        case placeholder_error::kind::empty: return "空の {}";
        case placeholder_error::kind::bad_name: return std::format( "使えない名前 {{{}}}", e.name );
        case placeholder_error::kind::stray_close: return "対になる { の無い }";
        }
        return {};
    }

    placeholder_scan placeholders_of( std::string_view text )
    {
        placeholder_scan out;
        for( std::size_t i = 0; i < text.size(); )
        {
            const char c = text[ i ];
            if( ( c == '{' || c == '}' ) && i + 1 < text.size() && text[ i + 1 ] == c )
            {
                i += 2;
                continue;
            }
            if( c == '}' )
            {
                out.errors.push_back( { placeholder_error::kind::stray_close, {} } );
                ++i;
                continue;
            }
            if( c != '{' )
            {
                ++i;
                continue;
            }
            const std::optional<brace> b = brace_at( text, i );
            if( !b )
            {
                out.errors.push_back( { placeholder_error::kind::unclosed, {} } );
                break;
            }
            if( b->name.empty() )
            {
                out.errors.push_back( { placeholder_error::kind::empty, {} } );
            }
            else if( !is_string_key( b->name ) )
            {
                out.errors.push_back( { placeholder_error::kind::bad_name, std::string( b->name ) } );
            }
            else if( std::ranges::find( out.names, b->name ) == out.names.end() )
            {
                out.names.emplace_back( b->name );
            }
            i = b->end;
        }
        std::ranges::sort( out.names );
        return out;
    }

    bool is_string_key( std::string_view key ) noexcept { return !key.empty() && std::ranges::all_of( key, key_char ); }

    std::string escape_string( std::string_view text )
    {
        std::string out;
        for( const char c : text )
        {
            if( c == '\n' )
            {
                out += "\\n";
            }
            else if( c == '\\' )
            {
                out += "\\\\";
            }
            else if( c != '\r' )
            {
                out += c;
            }
        }
        return out;
    }

    std::string unescape_string( std::string_view text )
    {
        std::string out;
        for( std::size_t i = 0; i < text.size(); ++i )
        {
            if( text[ i ] == '\\' && i + 1 < text.size() && ( text[ i + 1 ] == 'n' || text[ i + 1 ] == '\\' ) )
            {
                out += text[ i + 1 ] == 'n' ? '\n' : '\\';
                ++i;
                continue;
            }
            out += text[ i ];
        }
        return out;
    }

    std::vector<std::pair<std::string, std::string>> parse_strings( std::string_view text, std::string_view file_name, std::vector<std::string>& messages )
    {
        std::vector<std::pair<std::string, std::string>> out;
        for( const key_value::line& l : key_value::lines( text ) )
        {
            if( !l.has_equal || !is_string_key( l.key ) )
            {
                messages.push_back( std::format( "{}:{}: キー = 文字 と書きます(キーは英数字と . _ -)", file_name, l.number ) );
                continue;
            }
            const auto same = std::ranges::find( out, l.key, &std::pair<std::string, std::string>::first );
            if( same != out.end() )
            {
                messages.push_back( std::format( "{}:{}: キー {} を 2 回書いています(後のものを使います)", file_name, l.number, l.key ) );
                same->second = unescape_string( l.value );
                continue;
            }
            out.emplace_back( std::string( l.key ), unescape_string( l.value ) );
        }
        return out;
    }

    std::vector<std::string> string_table::load( std::string_view language_name, std::string_view text, std::string_view file_name )
    {
        std::vector<std::string> messages;
        const std::vector<std::pair<std::string, std::string>> entries = parse_strings( text, file_name, messages );
        const std::string tag = normalized( language_name );
        auto found = std::ranges::find( m_tables, tag, &table::tag );
        if( found == m_tables.end() )
        {
            m_tables.push_back( { .language = std::string( language_name ), .tag = tag, .texts = {} } );
            found = m_tables.end() - 1;
        }
        found->texts.clear();
        for( const auto& [ key, value ] : entries )
        {
            found->texts.insert_or_assign( key, value );
        }
        choose();
        return messages;
    }

    void string_table::remove( std::string_view tag )
    {
        std::erase_if( m_tables, [ tag = normalized( tag ) ]( const table& t ) { return t.tag == tag; } );
        choose();
    }

    void string_table::clear()
    {
        m_tables.clear();
        choose();
    }

    void string_table::set_fallback( std::string_view tag )
    {
        m_fallback = std::string( tag );
        choose();
    }

    void string_table::set_language( std::string_view tag )
    {
        m_requested = std::string( tag );
        choose();
    }

    // 求められた言語の表(詳しいタグから)と頼りの言語の表を選び直す(表の並びが変わったときも)
    void string_table::choose()
    {
        m_current = nullptr;
        for( const std::string& tag : language_fallbacks( m_requested ) )
        {
            if( ( m_current = find_table( tag ) ) != nullptr )
            {
                break;
            }
        }
        m_fallback_table = find_table( normalized( m_fallback ) );
        const table* shown = m_current ? m_current : m_fallback_table;
        m_language = shown ? shown->language : std::string();
        ++m_version;
    }

    std::vector<std::string> string_table::languages() const
    {
        std::vector<std::string> out;
        for( const table& t : m_tables )
        {
            out.push_back( t.language );
        }
        return out;
    }

    std::optional<std::string_view> string_table::find( std::string_view key ) const
    {
        for( const table* t : { m_current, m_fallback_table } )
        {
            if( t != nullptr )
            {
                if( const auto it = t->texts.find( std::string( key ) ); it != t->texts.end() )
                {
                    return it->second;
                }
            }
        }
        return std::nullopt;
    }

    std::optional<std::string_view> string_table::find_in( std::string_view tag, std::string_view key ) const
    {
        if( const table* t = find_table( normalized( tag ) ) )
        {
            if( const auto it = t->texts.find( std::string( key ) ); it != t->texts.end() )
            {
                return it->second;
            }
        }
        return std::nullopt;
    }

    const string_table::table* string_table::find_table( std::string_view tag ) const noexcept
    {
        if( tag.empty() )
        {
            return nullptr;
        }
        const auto found = std::ranges::find( m_tables, tag, &table::tag );
        return found == m_tables.end() ? nullptr : &*found;
    }
}
