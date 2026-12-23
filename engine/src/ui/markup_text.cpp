#include "ui/markup_text.h"

#include "ne/core/ascii.h"

#include <vector>

namespace ne::ui
{
    namespace
    {
        // 空白と改行の続きを1つの空白にし、前後の空白を除く
        std::string collapse_spaces( std::string_view s )
        {
            std::string out;
            out.reserve( s.size() );
            bool space = false;
            for( const char c : s )
            {
                if( ascii::is_space( c ) )
                {
                    space = true;
                    continue;
                }
                if( space && !out.empty() )
                {
                    out.push_back( ' ' );
                }
                space = false;
                out.push_back( c );
            }
            return out;
        }

        std::vector<std::string_view> split_lines( std::string_view s )
        {
            std::vector<std::string_view> lines;
            while( true )
            {
                const std::size_t end = s.find( '\n' );
                std::string_view line = s.substr( 0, end );
                if( line.ends_with( '\r' ) )
                {
                    line.remove_suffix( 1 );
                }
                lines.push_back( line );
                if( end == std::string_view::npos )
                {
                    return lines;
                }
                s.remove_prefix( end + 1 );
            }
        }

        // タブを、8 字ごとの位置までの空白にする
        std::string expand_tabs( std::string_view line )
        {
            constexpr std::size_t tab = 8;
            std::string out;
            std::size_t column = 0;
            for( const char c : line )
            {
                const std::size_t width = c == '\t' ? tab - column % tab : 1;
                out.append( width, c == '\t' ? ' ' : c );
                column += ( static_cast<unsigned char>( c ) & 0xC0 ) == 0x80 ? 0 : width;   // UTF-8 の続きのバイトは数えない
            }
            return out;
        }

        // 改行を残す。タグのすぐ後と閉じタグの前の、空白だけの行は、.nui を読みやすく書くためのものなので除く
        std::string keep_lines( std::string_view raw, bool keep_spaces )
        {
            std::vector<std::string_view> lines = split_lines( raw );
            const auto blank = []( std::string_view line ) { return ascii::trim_blanks( line ).empty(); };
            if( lines.size() > 1 && blank( lines.back() ) )
            {
                lines.pop_back();
            }
            if( lines.size() > 1 && blank( lines.front() ) )
            {
                lines.erase( lines.begin() );
            }
            std::string out;
            for( std::size_t i = 0; i < lines.size(); ++i )
            {
                out += i > 0 ? "\n" : "";
                out += keep_spaces ? expand_tabs( lines[ i ] ) : collapse_spaces( lines[ i ] );
            }
            return out;
        }
    }

    std::string decode_markup_entities( std::string_view s, bool only_newline )
    {
        std::string out;
        out.reserve( s.size() );
        for( std::size_t i = 0; i < s.size(); )
        {
            if( s[ i ] == '&' )
            {
                struct entity
                {
                    std::string_view name;
                    char value;
                    bool always;
                };
                constexpr entity entities[] = { { "&#10;", '\n', true }, { "&lt;", '<', false },  { "&gt;", '>', false },
                                                { "&amp;", '&', false }, { "&quot;", '"', false }, { "&apos;", '\'', false } };
                bool replaced = false;
                for( const entity& e : entities )
                {
                    if( ( e.always || !only_newline ) && s.substr( i ).starts_with( e.name ) )
                    {
                        out.push_back( e.value );
                        i += e.name.size();
                        replaced = true;
                        break;
                    }
                }
                if( replaced )
                {
                    continue;
                }
            }
            out.push_back( s[ i ] );
            ++i;
        }
        return out;
    }

    std::string markup_text( std::string_view raw, white_space_collapse collapse, bool rich )
    {
        const std::string spaced = collapse == white_space_collapse::collapse ? collapse_spaces( raw ) : keep_lines( raw, collapse == white_space_collapse::preserve );
        return decode_markup_entities( spaced, rich );   // 空白をまとめた後に直すので、&#10; はいつも改行になる
    }
}
