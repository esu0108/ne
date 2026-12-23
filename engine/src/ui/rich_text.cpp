// リッチテキストを読む(書き方は ne/ui/rich_text.h)

#include "ne/ui/rich_text.h"

#include "ne/core/ascii.h"
#include "ne/core/log.h"
#include "ne/ui/style_sheet.h"

#include <charconv>
#include <format>

namespace ne::ui
{
    namespace
    {
        std::string_view unquote( std::string_view s ) noexcept
        {
            s = ascii::trim_blanks( s );
            if( s.size() >= 2 && ( ( s.front() == '"' && s.back() == '"' ) || ( s.front() == '\'' && s.back() == '\'' ) ) )
            {
                s = s.substr( 1, s.size() - 2 );
            }
            return s;
        }

        std::optional<float> parse_number( std::string_view s ) noexcept
        {
            s = ascii::trim_blanks( s );
            float value = 0.0f;
            const auto [ end, ec ] = std::from_chars( s.data(), s.data() + s.size(), value );
            if( s.empty() || ec != std::errc() || end != s.data() + s.size() )
            {
                return std::nullopt;
            }
            return value;
        }

        // 開いているタグ(スタイルの差分)
        struct open_tag
        {
            std::string name;
            rich_text_format format;   // このタグが足すもの
        };

        void merge( rich_text_format& into, const rich_text_format& f )
        {
            into.scale *= f.scale;
            if( f.weight )
            {
                into.weight = f.weight;
            }
            if( f.italic )
            {
                into.italic = f.italic;
            }
            if( f.fill )
            {
                into.fill = f.fill;
            }
            if( f.underline )
            {
                into.underline = f.underline;
            }
            if( f.strikeout )
            {
                into.strikeout = f.strikeout;
            }
            into.classes.insert( into.classes.end(), f.classes.begin(), f.classes.end() );
            if( !f.family.empty() )
            {
                into.family = f.family;
            }
        }

        // タグの中身(< > の間)をスタイルにする。読めなければ理由を返す
        std::optional<std::string> parse_tag( std::string_view name, std::string_view value, bool has_value, rich_text_format& out )
        {
            if( name == "b" && !has_value )
            {
                out.weight = 700.0f;
            }
            else if( name == "i" && !has_value )
            {
                out.italic = true;
            }
            else if( name == "w" )
            {
                const auto v = parse_number( value );
                if( !v || *v < 1.0f || *v > 1000.0f )
                {
                    return std::format( "太さ \"{}\" を読めません(1〜1000)", value );
                }
                out.weight = *v;
            }
            else if( name == "color" )
            {
                const auto c = parse_style_color( unquote( value ) );
                if( !c )
                {
                    return std::format( "色 \"{}\" を読めません", value );
                }
                out.fill = c;
            }
            else if( name == "size" )
            {
                const auto v = parse_number( unquote( value ) );
                if( !v || *v <= 0.0f )
                {
                    return std::format( "大きさ \"{}\" を読めません(0 より大きい倍率)", value );
                }
                out.scale = *v;
            }
            else if( name == "u" && !has_value )
            {
                out.underline = true;
            }
            else if( name == "s" && !has_value )
            {
                out.strikeout = true;
            }
            else if( name == "span" )
            {
                // <span class=a> / <span class="a b">
                const std::string_view attribute = ascii::trim_blanks( value );
                if( !attribute.starts_with( "class" ) || ascii::trim_blanks( attribute.substr( 5 ) ).empty() || ascii::trim_blanks( attribute.substr( 5 ) ).front() != '=' )
                {
                    return std::string( "span には class=名前 を書きます" );
                }
                std::string_view classes = unquote( ascii::trim_blanks( attribute.substr( 5 ) ).substr( 1 ) );
                while( !classes.empty() )
                {
                    const std::size_t space = classes.find_first_of( " \t" );
                    const std::string_view word = classes.substr( 0, space );
                    if( !word.empty() )
                    {
                        out.classes.push_back( class_id( word ) );
                    }
                    classes = space == std::string_view::npos ? std::string_view() : classes.substr( space + 1 );
                }
                if( out.classes.empty() )
                {
                    return std::string( "span の class が空です" );
                }
            }
            else if( name == "font" )
            {
                const std::string_view family = unquote( value );
                if( family.empty() )
                {
                    return std::string( "font には系統の名前を書きます(<font=名前>)" );
                }
                out.family = family;
            }
            else if( name == "img" )
            {
                const std::string_view image_name = unquote( value );
                if( image_name.empty() )
                {
                    return std::string( "img には名前を書きます(<img=名前>)" );
                }
                out.image = image_name;
            }
            else
            {
                return std::format( "知らないタグ <{}>", name );
            }
            return std::nullopt;
        }

        // リッチテキストを読む(開いているタグを積み、スタイルが変わるたびに範囲を閉じる)
        class rich_text_parser
        {
        public:
            explicit rich_text_parser( std::string_view name ) : m_name( name ) {}

            rich_text run( std::string_view markup )
            {
                m_out.text.reserve( markup.size() );
                std::size_t i = 0;
                while( i < markup.size() )
                {
                    const char c = markup[ i ];
                    if( c != '<' )
                    {
                        m_out.text.push_back( c );
                        ++i;
                        continue;
                    }
                    if( i + 1 < markup.size() && markup[ i + 1 ] == '<' )
                    {
                        m_out.text.push_back( '<' );
                        i += 2;
                        continue;
                    }
                    const std::size_t close = markup.find( '>', i + 1 );
                    if( close == std::string_view::npos )
                    {
                        report( i, "タグが > で閉じていません" );
                        m_out.text.append( markup.substr( i ) );
                        break;
                    }
                    const std::string_view whole = markup.substr( i, close + 1 - i );
                    const std::string_view inside = ascii::trim_blanks( markup.substr( i + 1, close - i - 1 ) );
                    if( inside.starts_with( '/' ) )
                    {
                        close_tag( inside, whole, i );
                    }
                    else
                    {
                        open_tag_at( inside, whole, i );
                    }
                    i = close + 1;
                }
                close_span();
                return std::move( m_out );
            }

        private:
            void report( std::size_t at, const std::string& why )
            {
                log_warning( "リッチテキスト {}:{}: {}", m_name, at, why );
                ++m_out.errors;
            }

            // 今のスタイルの範囲を閉じる(空の範囲とスタイルの無い範囲は作らない。前と同じスタイルなら続ける)
            void close_span()
            {
                const u32 end = static_cast<u32>( m_out.text.size() );
                if( end > m_span_start && !m_current.empty() )
                {
                    if( !m_out.spans.empty() && m_out.spans.back().end == m_span_start && m_out.spans.back().format == m_current && m_current.image.empty() )
                    {
                        m_out.spans.back().end = end;
                    }
                    else
                    {
                        m_out.spans.push_back( { m_span_start, end, m_current } );
                    }
                }
                m_span_start = end;
            }

            void restack()
            {
                close_span();
                m_current = {};
                for( const open_tag& t : m_stack )
                {
                    merge( m_current, t.format );
                }
            }

            // 閉じタグ: 一番近い同じ名前を閉じる
            void close_tag( std::string_view inside, std::string_view whole, std::size_t at )
            {
                const std::string_view tag = ascii::trim_blanks( inside.substr( 1 ) );
                auto it = m_stack.rbegin();
                while( it != m_stack.rend() && it->name != tag )
                {
                    ++it;
                }
                if( it == m_stack.rend() )
                {
                    report( at, std::format( "開いていないタグ </{}>", tag ) );
                    m_out.text.append( whole );
                    return;
                }
                m_stack.erase( std::next( it ).base(), m_stack.end() );
                restack();
            }

            void open_tag_at( std::string_view inside, std::string_view whole, std::size_t at )
            {
                const bool self_closing = inside.ends_with( '/' );
                if( self_closing )
                {
                    inside = ascii::trim_blanks( inside.substr( 0, inside.size() - 1 ) );
                }
                const std::size_t split = inside.find_first_of( "= \t" );
                const std::string_view tag = inside.substr( 0, split );
                std::string_view value;
                bool has_value = false;
                if( split != std::string_view::npos )
                {
                    has_value = true;
                    value = inside[ split ] == '=' ? inside.substr( split + 1 ) : ascii::trim_blanks( inside.substr( split ) );
                }
                rich_text_format format;
                if( const auto error = parse_tag( tag, value, has_value, format ) )
                {
                    report( at, *error );
                    m_out.text.append( whole );
                    return;
                }
                if( !format.image.empty() )
                {
                    add_image( format.image );
                    return;
                }
                if( !self_closing )   // 中身の無いタグは何もしない
                {
                    m_stack.push_back( { std::string( tag ), std::move( format ) } );
                    restack();
                }
            }

            // 画像は1字の範囲(今のスタイルも持つ)
            void add_image( const std::string& image_name )
            {
                close_span();
                const rich_text_format outer = m_current;
                m_current.image = image_name;
                m_out.text.append( object_replacement_character );
                close_span();
                m_current = outer;
            }

            std::string_view m_name;
            rich_text m_out;
            std::vector<open_tag> m_stack;
            rich_text_format m_current;   // 開いているタグを重ねたもの
            u32 m_span_start = 0;
        };
    }

    rich_text parse_rich_text( std::string_view markup, std::string_view name )
    {
        return rich_text_parser( name ).run( markup );
    }
}
