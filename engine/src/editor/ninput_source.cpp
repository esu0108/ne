#include "ninput_source.h"

#include "ne/core/ascii.h"
#include "ne/platform/input_map.h"

#include <algorithm>

namespace ne::editor
{
    namespace
    {
        std::string replace( std::string_view text, std::size_t from, std::size_t to, std::string_view with )
        {
            std::string out( text.substr( 0, from ) );
            out += with;
            out += text.substr( to );
            return out;
        }
    }

    ninput_source ninput_source::parse( std::string_view text )
    {
        ninput_source out;
        u32 number = 0;
        std::size_t k = 0;
        while( k <= text.size() )
        {
            const std::size_t nl = text.find( '\n', k );
            const std::size_t line_end = nl == std::string_view::npos ? text.size() : nl;
            ++number;
            std::size_t content_end = std::min( text.find( '#', k ), line_end );
            while( content_end > k && ascii::is_line_space( text[ content_end - 1 ] ) )
            {
                --content_end;
            }
            std::size_t p = k;
            while( p < content_end && ascii::is_line_space( text[ p ] ) )
            {
                ++p;
            }
            if( p < content_end )
            {
                ninput_line l;
                l.number = number;
                l.begin = static_cast<u32>( k );
                l.end = static_cast<u32>( line_end > k && text[ line_end - 1 ] == '\r' ? line_end - 1 : line_end );
                l.action_begin = static_cast<u32>( p );
                while( p < content_end && !ascii::is_line_space( text[ p ] ) )
                {
                    ++p;
                }
                l.action_end = static_cast<u32>( p );
                l.action = std::string( text.substr( l.action_begin, l.action_end - l.action_begin ) );
                while( p < content_end && ascii::is_line_space( text[ p ] ) )
                {
                    ++p;
                }
                l.input_begin = p < content_end ? static_cast<u32>( p ) : l.action_end;
                l.input_end = p < content_end ? static_cast<u32>( content_end ) : l.action_end;
                // 入力と修飾の言葉
                std::vector<std::string_view> words;
                for( std::size_t w = l.input_begin; w < l.input_end; )
                {
                    while( w < l.input_end && ascii::is_line_space( text[ w ] ) )
                    {
                        ++w;
                    }
                    const std::size_t from = w;
                    while( w < l.input_end && !ascii::is_line_space( text[ w ] ) )
                    {
                        ++w;
                    }
                    if( w > from )
                    {
                        words.push_back( text.substr( from, w - from ) );
                    }
                }
                if( !words.empty() )
                {
                    l.source = std::string( words[ 0 ] );
                }
                for( std::size_t i = 1; i < words.size(); ++i )
                {
                    if( words[ i ].starts_with( "scale=" ) )
                    {
                        l.scale = std::string( words[ i ].substr( 6 ) );
                    }
                    else
                    {
                        l.direction = std::string( words[ i ] );
                    }
                }
                const platform::input_map_parse_result check =
                    platform::parse_input_map( text.substr( l.begin, l.end - l.begin ), "" );
                l.valid = check.errors == 0;
                if( !l.valid )
                {
                    const std::string& m = check.messages.front();
                    const std::size_t colon = m.find( ": " );
                    l.message = colon == std::string::npos ? m : m.substr( colon + 2 );
                }
                out.lines.push_back( std::move( l ) );
            }
            if( nl == std::string_view::npos )
            {
                break;
            }
            k = nl + 1;
        }
        return out;
    }

    std::vector<std::string> ninput_source::actions() const
    {
        std::vector<std::string> out;
        for( const ninput_line& l : lines )
        {
            if( std::ranges::find( out, l.action ) == out.end() )
            {
                out.push_back( l.action );
            }
        }
        return out;
    }

    std::vector<u32> ninput_source::lines_of( std::string_view action ) const
    {
        std::vector<u32> out;
        for( u32 i = 0; i < lines.size(); ++i )
        {
            if( lines[ i ].action == action )
            {
                out.push_back( i );
            }
        }
        return out;
    }

    std::string ninput_compose( std::string_view source, std::string_view direction, std::string_view scale )
    {
        std::string out( source );
        if( !direction.empty() )
        {
            out += " ";
            out += direction;
        }
        if( !scale.empty() )
        {
            out += " scale=";
            out += scale;
        }
        return out;
    }

    std::string ninput_set_input( std::string_view text, const ninput_line& line, std::string_view input )
    {
        if( line.input_begin == line.action_end )   // 入力が無かった行
        {
            return replace( text, line.action_end, line.action_end, " " + std::string( input ) );
        }
        return replace( text, line.input_begin, line.input_end, input );
    }

    std::string ninput_remove_line( std::string_view text, const ninput_line& line )
    {
        std::size_t to = line.end;
        while( to < text.size() && text[ to ] != '\n' )
        {
            ++to;
        }
        if( to < text.size() )
        {
            ++to;   // 改行ごと
        }
        return replace( text, line.begin, to, "" );
    }

    std::string ninput_add( std::string_view text, const ninput_source& source, std::string_view action, std::string_view input )
    {
        const std::vector<u32> own = source.lines_of( action );
        // 入力の列: 同じアクションの最後の行か、ファイルの最後の行に合わせる
        const ninput_line* reference = !own.empty() ? &source.lines[ own.back() ] : source.lines.empty() ? nullptr : &source.lines.back();
        std::size_t column = action.size() + 1;
        std::string indent;
        if( reference != nullptr )
        {
            indent = std::string( text.substr( reference->begin, reference->action_begin - reference->begin ) );
            column = std::max<std::size_t>( column, reference->input_begin - reference->action_begin );
        }
        std::string row = indent + std::string( action );
        row.append( column - action.size(), ' ' );
        row += input;
        if( !own.empty() )
        {
            const ninput_line& last = source.lines[ own.back() ];
            std::size_t at = last.end;
            while( at < text.size() && text[ at ] != '\n' )
            {
                ++at;
            }
            if( at < text.size() )
            {
                return replace( text, at + 1, at + 1, row + "\n" );
            }
            return replace( text, at, at, "\n" + row );
        }
        std::string out( text );
        if( !out.empty() && out.back() != '\n' )
        {
            out += '\n';
        }
        out += row + "\n";
        return out;
    }

    std::string ninput_rename( std::string_view text, const ninput_source& source, std::string_view from, std::string_view to )
    {
        std::string out( text );
        const std::vector<u32> own = source.lines_of( from );
        for( auto it = own.rbegin(); it != own.rend(); ++it )   // 後ろから(前の位置がずれない)
        {
            const ninput_line& l = source.lines[ *it ];
            // 入力の列を保つ(名前が長くなって詰まるなら空白 1 つ)
            const std::size_t gap = l.input_begin > l.action_end ? l.input_begin - l.action_end : 0;
            const std::size_t width = l.action_end - l.action_begin + gap;
            std::string with( to );
            if( l.input_begin > l.action_end )
            {
                with.append( width > to.size() ? width - to.size() : 1, ' ' );
                out = replace( out, l.action_begin, l.input_begin, with );
            }
            else
            {
                out = replace( out, l.action_begin, l.action_end, with );
            }
        }
        return out;
    }

    std::string ninput_remove_action( std::string_view text, const ninput_source& source, std::string_view action )
    {
        std::string out( text );
        const std::vector<u32> own = source.lines_of( action );
        for( auto it = own.rbegin(); it != own.rend(); ++it )
        {
            out = ninput_remove_line( out, source.lines[ *it ] );
        }
        return out;
    }
}
