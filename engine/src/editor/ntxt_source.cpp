#include "ntxt_source.h"

#include "ne/ui/string_table.h"

#include <algorithm>
#include <format>

namespace ne::editor
{
    namespace
    {
        bool blank( char c ) noexcept { return c == ' ' || c == '\t' || c == '\r'; }

        // 最後の . の前(無ければ空)
        std::string_view group_of( std::string_view key ) noexcept
        {
            const std::size_t dot = key.rfind( '.' );
            return dot == std::string_view::npos ? std::string_view() : key.substr( 0, dot );
        }

        std::string_view newline_of( std::string_view text ) noexcept
        {
            const std::size_t n = text.find( '\n' );
            return n != std::string_view::npos && n > 0 && text[ n - 1 ] == '\r' ? "\r\n" : "\n";
        }

        // 行の終わりの改行の後(無ければ文字の終わり)
        std::size_t after_line( std::string_view text, const ntxt_line& l ) noexcept
        {
            const std::size_t n = text.find( '\n', l.end );
            return n == std::string_view::npos ? text.size() : n + 1;
        }
    }

    ntxt_source ntxt_source::parse( std::string_view text )
    {
        ntxt_source out;
        std::size_t at = text.starts_with( "\xEF\xBB\xBF" ) ? 3 : 0;   // BOM
        u32 number = 0;
        while( at < text.size() )
        {
            ++number;
            const std::size_t newline = std::min( text.find( '\n', at ), text.size() );
            std::size_t begin = at;
            std::size_t end = newline;
            at = newline + 1;
            while( end > begin && blank( text[ end - 1 ] ) )
            {
                --end;
            }
            const std::size_t line_end = end;
            while( begin < end && blank( text[ begin ] ) )
            {
                ++begin;
            }
            if( begin == end || text[ begin ] == '#' )
            {
                continue;
            }
            ntxt_line l;
            l.number = number;
            l.begin = static_cast<u32>( begin );
            l.end = static_cast<u32>( line_end );
            l.value_begin = l.value_end = l.end;
            const std::string_view row = text.substr( begin, end - begin );
            const std::size_t eq = row.find( '=' );
            std::string_view key = eq == std::string_view::npos ? std::string_view() : row.substr( 0, eq );
            while( !key.empty() && blank( key.back() ) )
            {
                key.remove_suffix( 1 );
            }
            if( eq == std::string_view::npos || !ui::is_string_key( key ) )
            {
                l.valid = false;
                l.key = std::string( key );
                l.problem = ntxt_problem::not_key_value;
                out.lines.push_back( std::move( l ) );
                continue;
            }
            std::size_t value = begin + eq + 1;
            while( value < end && blank( text[ value ] ) )
            {
                ++value;
            }
            l.key = std::string( key );
            l.value_begin = static_cast<u32>( value );
            l.value_end = static_cast<u32>( end );
            l.value = ui::unescape_string( text.substr( value, end - value ) );
            if( out.find( l.key ) != nullptr )
            {
                l.problem = ntxt_problem::duplicate;
            }
            out.lines.push_back( std::move( l ) );
        }
        return out;
    }

    const ntxt_line* ntxt_source::find( std::string_view key ) const noexcept
    {
        const auto found = std::ranges::find_if( lines.rbegin(), lines.rend(), [ & ]( const ntxt_line& l ) { return l.valid && l.key == key; } );
        return found == lines.rend() ? nullptr : &*found;
    }

    std::vector<std::string> ntxt_source::keys() const
    {
        std::vector<std::string> out;
        for( const ntxt_line& l : lines )
        {
            if( l.valid && std::ranges::find( out, l.key ) == out.end() )
            {
                out.push_back( l.key );
            }
        }
        return out;
    }

    std::size_t ntxt_source::problem_count() const noexcept
    {
        return static_cast<std::size_t>( std::ranges::count_if( lines, []( const ntxt_line& l ) { return l.problem != ntxt_problem::none; } ) );
    }

    std::string ntxt_set( std::string_view text, const ntxt_source& source, std::string_view key, std::string_view value )
    {
        const std::string escaped = ui::escape_string( value );
        std::string out( text );
        if( const ntxt_line* l = source.find( key ) )
        {
            // "key =値" のように空白が無ければ 1 つ空ける
            const bool spaced = l->value_begin == l->value_end && ( l->value_begin == 0 || !blank( text[ l->value_begin - 1 ] ) ) && !escaped.empty();
            out.replace( l->value_begin, l->value_end - l->value_begin, spaced ? " " + escaped : escaped );
            return out;
        }
        // 同じ組の最後の行の後。無ければ最後
        const std::string_view newline = newline_of( text );
        const std::string line = std::format( "{} = {}", key, escaped );
        const std::string_view group = group_of( key );
        const auto same = std::ranges::find_if( source.lines.rbegin(), source.lines.rend(),
                                                [ & ]( const ntxt_line& l ) { return l.valid && !group.empty() && group_of( l.key ) == group; } );
        if( same != source.lines.rend() )
        {
            const std::size_t at = after_line( text, *same );
            const bool ends = at > 0 && text[ at - 1 ] == '\n';
            out.insert( at, ends ? line + std::string( newline ) : std::string( newline ) + line );
            return out;
        }
        if( !out.empty() && out.back() != '\n' )
        {
            out += newline;
        }
        out += line;
        out += newline;
        return out;
    }

    std::string ntxt_remove( std::string_view text, const ntxt_source& source, std::string_view key )
    {
        std::string out( text );
        for( auto l = source.lines.rbegin(); l != source.lines.rend(); ++l )   // 後ろから(前の位置がずれない)
        {
            if( l->key == key )
            {
                std::size_t begin = l->begin;
                while( begin > 0 && text[ begin - 1 ] != '\n' )   // 行の頭の空白も
                {
                    --begin;
                }
                out.erase( begin, after_line( text, *l ) - begin );
            }
        }
        return out;
    }

    std::string ntxt_rename( std::string_view text, const ntxt_source& source, std::string_view from, std::string_view to )
    {
        std::string out( text );
        for( auto l = source.lines.rbegin(); l != source.lines.rend(); ++l )
        {
            if( l->valid && l->key == from )
            {
                out.replace( l->begin, from.size(), to );
            }
        }
        return out;
    }
}
