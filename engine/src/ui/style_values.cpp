// スタイルの値(数・長さ・時間・色・辺・曲線・グリッドのトラック・角度)を読む

#include "ui/style_parsing.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <utility>

namespace ne::ui::detail
{
    std::string_view trim( std::string_view s ) noexcept
    {
        while( !s.empty() && ( s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n' ) )
        {
            s.remove_prefix( 1 );
        }
        while( !s.empty() && ( s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n' ) )
        {
            s.remove_suffix( 1 );
        }
        return s;
    }

    namespace
    {
        constexpr char lower_ascii( char c ) noexcept
        {
            return c >= 'A' && c <= 'Z' ? static_cast<char>( c - 'A' + 'a' ) : c;
        }
    }

    bool iequals( std::string_view a, std::string_view b ) noexcept
    {
        return a.size() == b.size() && std::equal( a.begin(), a.end(), b.begin(), []( char x, char y ) { return lower_ascii( x ) == lower_ascii( y ); } );
    }

    bool iends_with( std::string_view s, std::string_view suffix ) noexcept
    {
        return s.size() >= suffix.size() && iequals( s.substr( s.size() - suffix.size() ), suffix );
    }

    bool istarts_with( std::string_view s, std::string_view prefix ) noexcept
    {
        return s.size() >= prefix.size() && iequals( s.substr( 0, prefix.size() ), prefix );
    }

    std::string to_lower( std::string_view s )
    {
        std::string out( s );
        std::ranges::transform( out, out.begin(), lower_ascii );
        return out;
    }

    // 括弧の外のカンマ・空白で分ける
    std::vector<std::string_view> split( std::string_view s, char separator )
    {
        std::vector<std::string_view> out;
        int depth = 0;
        std::size_t begin = 0;
        for( std::size_t i = 0; i <= s.size(); ++i )
        {
            const char c = i < s.size() ? s[ i ] : separator;
            if( c == '(' )
            {
                ++depth;
            }
            else if( c == ')' )
            {
                --depth;
            }
            const bool split_here = depth == 0 && ( separator == ' ' ? ( c == ' ' || c == '\t' || i == s.size() ) : c == separator );
            if( split_here )
            {
                const std::string_view part = trim( s.substr( begin, i - begin ) );
                if( !part.empty() || separator != ' ' )
                {
                    out.push_back( part );
                }
                begin = i + 1;
            }
        }
        if( separator == ' ' )
        {
            std::erase_if( out, []( std::string_view v ) { return v.empty(); } );
        }
        return out;
    }

    std::optional<float> parse_number( std::string_view s ) noexcept
    {
        s = trim( s );
        if( is_math( s ) )
        {
            const auto m = parse_math( s );
            return m && m->number ? std::optional<float>( m->value.value ) : std::nullopt;
        }
        if( s.empty() )
        {
            return std::nullopt;
        }
        if( s.front() == '+' )
        {
            s.remove_prefix( 1 );
        }
        float value = 0.0f;
        const auto [ end, ec ] = std::from_chars( s.data(), s.data() + s.size(), value );
        if( ec != std::errc() || end != s.data() + s.size() )
        {
            return std::nullopt;
        }
        return value;
    }

    // --- 字の大きさ・画面の大きさに依る長さの基準 ---

    namespace
    {
        thread_local const length_bases* t_length_bases = nullptr;   // length_base_scope で置いたもの
        thread_local context_use t_context_relative;                 // scope の外で基準に依る値を読んだ
    }

    length_base_scope::length_base_scope( const length_bases& lengths ) noexcept : m_previous( t_length_bases ), m_lengths( lengths )
    {
        t_length_bases = &m_lengths;
    }

    length_base_scope::~length_base_scope()
    {
        t_length_bases = m_previous;
    }

    length_bases current_length_bases( bool viewport ) noexcept
    {
        if( t_length_bases )
        {
            return *t_length_bases;
        }
        t_context_relative = { .any = true, .viewport = t_context_relative.viewport || viewport };
        return {};
    }

    context_use take_context_relative() noexcept
    {
        return std::exchange( t_context_relative, {} );
    }

    namespace
    {
        // 画面の大きさに依る単位(vw・vh・vmin・vmax)。その単位でなければ空、数が読めなければ中が空
        std::optional<std::optional<float>> parse_viewport_length( std::string_view s ) noexcept
        {
            constexpr std::string_view units[] = { "vw", "vh", "vmin", "vmax" };
            for( std::size_t i = 0; i < std::size( units ); ++i )
            {
                if( !iends_with( s, units[ i ] ) )
                {
                    continue;
                }
                const auto v = parse_number( s.substr( 0, s.size() - units[ i ].size() ) );
                if( !v )
                {
                    return std::optional<float>();
                }
                const glm::vec2 viewport = current_length_bases( true ).viewport;
                const float base = i == 0 ? viewport.x : i == 1 ? viewport.y : i == 2 ? std::min( viewport.x, viewport.y ) : std::max( viewport.x, viewport.y );
                return std::optional<float>( *v * base * 0.01f );
            }
            return std::nullopt;
        }
    }

    // 数と単位(px は省略可。em・rem・vw・vh などは current_length_bases() の倍)
    std::optional<float> parse_pixels( std::string_view s ) noexcept
    {
        s = trim( s );
        if( is_math( s ) )
        {
            const auto m = parse_math( s );
            return m && m->value.kind == length::unit::pixels ? std::optional<float>( m->value.value ) : std::nullopt;
        }
        if( const auto v = parse_viewport_length( s ) )
        {
            return *v;
        }
        if( iends_with( s, "rem" ) || iends_with( s, "em" ) )
        {
            const bool root = iends_with( s, "rem" );
            const auto v = parse_number( s.substr( 0, s.size() - ( root ? 3 : 2 ) ) );
            if( !v )
            {
                return std::nullopt;
            }
            const length_bases lengths = current_length_bases();
            return *v * ( root ? lengths.rem : lengths.em );
        }
        if( iends_with( s, "px" ) )
        {
            s.remove_suffix( 2 );
        }
        return parse_number( s );
    }

    std::optional<length> parse_length( std::string_view s ) noexcept
    {
        s = trim( s );
        if( iequals( s, "auto" ) )
        {
            return length::automatic();
        }
        if( is_math( s ) )
        {
            const auto m = parse_math( s );
            return m ? std::optional<length>( m->value ) : std::nullopt;
        }
        if( s.ends_with( '%' ) )
        {
            const auto v = parse_number( s.substr( 0, s.size() - 1 ) );
            return v ? std::optional<length>( length::percent( *v ) ) : std::nullopt;
        }
        const auto v = parse_pixels( s );
        return v ? std::optional<length>( length::px( *v ) ) : std::nullopt;
    }

    std::optional<length> parse_size( std::string_view s ) noexcept
    {
        constexpr std::pair<std::string_view, length> words[] = { { "fit-content", length::fit_content() },
                                                                 { "min-content", length::min_content() },
                                                                 { "max-content", length::max_content() } };
        for( const auto& [ word, size ] : words )
        {
            if( iequals( trim( s ), word ) )
            {
                return size;
            }
        }
        return parse_length( s );
    }

    // 位置は和(割合 + ピクセル)だけで、下限・上限は持てない
    std::optional<offset_length> parse_offset( std::string_view s ) noexcept
    {
        const auto v = parse_length( s );
        if( !v || v->is_auto() )
        {
            return std::nullopt;
        }
        if( v->kind != length::unit::percent )
        {
            return offset_length( v->value );
        }
        return v->low == -length::no_limit && v->high == length::no_limit ? std::optional<offset_length>( offset_length( v->offset, v->value ) ) : std::nullopt;
    }

    // --- 式 ---

    namespace
    {
        constexpr std::string_view math_functions[] = { "calc", "min", "max", "clamp" };

        // 式を読む。値は math_value(数・ピクセル・割合 + ピクセルを範囲に収めたもの)で、これで表せない組み合わせは読めない
        class math_parser
        {
        public:
            explicit math_parser( std::string_view s ) noexcept : m_text( s ) {}

            std::optional<math_value> read_all()
            {
                const auto v = read_value();
                skip_spaces();
                return m_at == m_text.size() ? v : std::nullopt;
            }

        private:
            static bool relative( const math_value& v ) noexcept { return v.value.kind == length::unit::percent; }
            static bool bounded( const math_value& v ) noexcept { return v.value.low != -length::no_limit || v.value.high != length::no_limit; }

            // 数とほかの長さを混ぜたら、数は px とみなす(nss では px を省ける)
            static void unify( math_value& a, math_value& b ) noexcept
            {
                a.number = b.number = a.number && b.number;
            }

            static math_value scaled( math_value v, float k ) noexcept
            {
                length& l = v.value;
                l.value *= k;
                l.offset *= k;
                const float low = l.low;
                const float high = l.high;
                l.low = k > 0.0f ? low * k : k < 0.0f ? high * k : -length::no_limit;
                l.high = k > 0.0f ? high * k : k < 0.0f ? low * k : length::no_limit;
                return v;
            }

            static std::optional<math_value> sum( math_value a, math_value b ) noexcept
            {
                unify( a, b );
                if( !relative( a ) && relative( b ) )
                {
                    std::swap( a, b );
                }
                if( !relative( a ) )
                {
                    a.value.value += b.value.value;
                    return a;
                }
                if( relative( b ) )
                {
                    if( bounded( a ) || bounded( b ) )
                    {
                        return std::nullopt;
                    }
                    a.value.value += b.value.value;
                    a.value.offset += b.value.offset;
                    return a;
                }
                const float pixels = b.value.value;
                a.value.offset += pixels;
                a.value.low += pixels;
                a.value.high += pixels;
                return a;
            }

            static std::optional<math_value> product( const math_value& a, const math_value& b ) noexcept
            {
                if( !a.number && !b.number )
                {
                    return std::nullopt;   // 長さ × 長さ
                }
                return a.number ? scaled( b, a.value.value ) : scaled( a, b.value.value );
            }

            // min( a, b )(larger なら max)。割合を含むのは片方だけ
            static std::optional<math_value> extreme( math_value a, math_value b, bool larger ) noexcept
            {
                unify( a, b );
                if( !relative( a ) && relative( b ) )
                {
                    std::swap( a, b );
                }
                if( relative( b ) )
                {
                    return std::nullopt;
                }
                const float limit = b.value.value;
                const auto pick = [ & ]( float v ) { return larger ? std::max( v, limit ) : std::min( v, limit ); };
                if( !relative( a ) )
                {
                    a.value.value = pick( a.value.value );
                    return a;
                }
                // max( min( x, high ), low ) の形のまま: 上限の min は high と low の両方に、下限の max は low だけに効く
                a.value.low = pick( a.value.low );
                a.value.high = larger ? a.value.high : pick( a.value.high );
                return a;
            }

            void skip_spaces() noexcept
            {
                while( m_at < m_text.size() && is_space( m_text[ m_at ] ) )
                {
                    ++m_at;
                }
            }
            static bool is_space( char c ) noexcept { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
            // 空白を飛ばして c があれば読む。無ければ空白も飛ばさない(続く + と - の前の空白を見るため)
            bool take( char c ) noexcept
            {
                const std::size_t before = m_at;
                skip_spaces();
                if( m_at < m_text.size() && m_text[ m_at ] == c )
                {
                    ++m_at;
                    return true;
                }
                m_at = before;
                return false;
            }

            // + と - は、両側に空白が要る(CSS と同じ。10px -5px のような書き方を符号と間違えない)
            std::optional<char> take_sign() noexcept
            {
                const std::size_t before = m_at;
                skip_spaces();
                if( m_at > before && m_at + 1 < m_text.size() && ( m_text[ m_at ] == '+' || m_text[ m_at ] == '-' ) && is_space( m_text[ m_at + 1 ] ) )
                {
                    return m_text[ m_at++ ];
                }
                m_at = before;
                return std::nullopt;
            }

            std::optional<math_value> read_sum()
            {
                auto left = read_product();
                while( left )
                {
                    const std::optional<char> sign = take_sign();
                    if( !sign )
                    {
                        break;
                    }
                    const auto right = read_product();
                    left = right ? sum( *left, *sign == '-' ? scaled( *right, -1.0f ) : *right ) : std::nullopt;
                }
                return left;
            }

            std::optional<math_value> read_product()
            {
                auto left = read_value();
                while( left )
                {
                    const bool times = take( '*' );
                    if( !times && !take( '/' ) )
                    {
                        break;
                    }
                    const auto right = read_value();
                    if( !right )
                    {
                        return std::nullopt;
                    }
                    if( times )
                    {
                        left = product( *left, *right );
                    }
                    else
                    {
                        left = right->number && right->value.value != 0.0f ? std::optional( scaled( *left, 1.0f / right->value.value ) ) : std::nullopt;
                    }
                }
                return left;
            }

            // 括弧・関数・数(と単位)
            std::optional<math_value> read_value()
            {
                if( take( '(' ) )
                {
                    const auto v = read_nested();
                    return v && take( ')' ) ? v : std::nullopt;
                }
                skip_spaces();
                const std::size_t begin = m_at;
                while( m_at < m_text.size() && !is_space( m_text[ m_at ] ) && std::string_view( "()*/," ).find( m_text[ m_at ] ) == std::string_view::npos )
                {
                    ++m_at;
                }
                const std::string_view word = m_text.substr( begin, m_at - begin );
                if( m_at < m_text.size() && m_text[ m_at ] == '(' )
                {
                    ++m_at;
                    return read_function( word );
                }
                if( word.ends_with( '%' ) )
                {
                    const auto v = parse_number( word.substr( 0, word.size() - 1 ) );
                    return v ? std::optional( math_value{ .value = length::percent( *v ) } ) : std::nullopt;
                }
                if( const auto v = parse_number( word ) )
                {
                    return math_value{ .value = length::px( *v ), .number = true };
                }
                const auto v = parse_pixels( word );
                return v ? std::optional( math_value{ .value = length::px( *v ) } ) : std::nullopt;
            }

            // 入れ子の深さを限る(壊れた長い入力で呼び出しが深くなりすぎないように)
            std::optional<math_value> read_nested()
            {
                constexpr int max_depth = 32;
                if( m_depth >= max_depth )
                {
                    return std::nullopt;
                }
                ++m_depth;
                const auto v = read_sum();
                --m_depth;
                return v;
            }

            std::optional<math_value> read_function( std::string_view name )
            {
                std::vector<math_value> args;
                do
                {
                    const auto v = read_nested();
                    if( !v )
                    {
                        return std::nullopt;
                    }
                    args.push_back( *v );
                } while( take( ',' ) );
                if( !take( ')' ) )
                {
                    return std::nullopt;
                }
                if( iequals( name, "calc" ) )
                {
                    return args.size() == 1 ? std::optional( args[ 0 ] ) : std::nullopt;
                }
                if( iequals( name, "clamp" ) )   // clamp( 下限, 値, 上限 ) = max( 下限, min( 値, 上限 ) )
                {
                    const auto below = args.size() == 3 ? extreme( args[ 1 ], args[ 2 ], false ) : std::nullopt;
                    return below ? extreme( *below, args[ 0 ], true ) : std::nullopt;
                }
                const bool larger = iequals( name, "max" );
                if( !larger && !iequals( name, "min" ) )
                {
                    return std::nullopt;
                }
                std::optional<math_value> out = args[ 0 ];
                for( std::size_t i = 1; i < args.size() && out; ++i )
                {
                    out = extreme( *out, args[ i ], larger );
                }
                return out;
            }

            std::string_view m_text;
            std::size_t m_at = 0;
            int m_depth = 0;
        };
    }

    bool is_math( std::string_view s ) noexcept
    {
        s = trim( s );
        if( !s.ends_with( ')' ) )
        {
            return false;
        }
        const std::string_view name = s.substr( 0, s.find( '(' ) );
        return std::ranges::any_of( math_functions, [ & ]( std::string_view f ) { return iequals( f, name ); } );
    }

    std::optional<math_value> parse_math( std::string_view s ) noexcept
    {
        return math_parser( trim( s ) ).read_all();
    }

    std::optional<float> parse_seconds( std::string_view s ) noexcept
    {
        s = trim( s );
        if( iends_with( s, "ms" ) )
        {
            const auto v = parse_number( s.substr( 0, s.size() - 2 ) );
            return v ? std::optional<float>( *v / 1000.0f ) : std::nullopt;
        }
        if( iends_with( s, "s" ) )
        {
            return parse_number( s.substr( 0, s.size() - 1 ) );
        }
        return std::nullopt;
    }

    // 関数の形 name( a, b, ... ) の引数
    std::optional<std::vector<std::string_view>> function_arguments( std::string_view s, std::string_view name )
    {
        s = trim( s );
        if( !istarts_with( s, name ) )
        {
            return std::nullopt;
        }
        s = trim( s.substr( name.size() ) );
        if( s.size() < 2 || s.front() != '(' || s.back() != ')' )
        {
            return std::nullopt;
        }
        return split( s.substr( 1, s.size() - 2 ), ',' );
    }

    std::string unquote( std::string_view s )
    {
        s = trim( s );
        if( s.size() >= 2 && ( s.front() == '"' || s.front() == '\'' ) && s.back() == s.front() )
        {
            s = s.substr( 1, s.size() - 2 );
        }
        return std::string( s );
    }

    std::optional<std::string> parse_url( std::string_view s )
    {
        const auto args = function_arguments( s, "url" );
        if( !args || args->size() != 1 )
        {
            return std::nullopt;
        }
        std::string path = unquote( ( *args )[ 0 ] );
        return path.empty() ? std::nullopt : std::optional<std::string>( std::move( path ) );
    }

    namespace
    {
        // CSS の名前の色(148 個。CSS Color 4。transparent は別)
        struct named_color
        {
            std::string_view name;
            u32 rgb;
        };
        constexpr named_color named_colors[] = {
            { "aliceblue", 0xf0f8ff },       { "antiquewhite", 0xfaebd7 },  { "aqua", 0x00ffff },
            { "aquamarine", 0x7fffd4 },      { "azure", 0xf0ffff },         { "beige", 0xf5f5dc },
            { "bisque", 0xffe4c4 },          { "black", 0x000000 },         { "blanchedalmond", 0xffebcd },
            { "blue", 0x0000ff },            { "blueviolet", 0x8a2be2 },    { "brown", 0xa52a2a },
            { "burlywood", 0xdeb887 },       { "cadetblue", 0x5f9ea0 },     { "chartreuse", 0x7fff00 },
            { "chocolate", 0xd2691e },       { "coral", 0xff7f50 },         { "cornflowerblue", 0x6495ed },
            { "cornsilk", 0xfff8dc },        { "crimson", 0xdc143c },       { "cyan", 0x00ffff },
            { "darkblue", 0x00008b },        { "darkcyan", 0x008b8b },      { "darkgoldenrod", 0xb8860b },
            { "darkgray", 0xa9a9a9 },        { "darkgreen", 0x006400 },     { "darkgrey", 0xa9a9a9 },
            { "darkkhaki", 0xbdb76b },       { "darkmagenta", 0x8b008b },   { "darkolivegreen", 0x556b2f },
            { "darkorange", 0xff8c00 },      { "darkorchid", 0x9932cc },    { "darkred", 0x8b0000 },
            { "darksalmon", 0xe9967a },      { "darkseagreen", 0x8fbc8f },  { "darkslateblue", 0x483d8b },
            { "darkslategray", 0x2f4f4f },   { "darkslategrey", 0x2f4f4f }, { "darkturquoise", 0x00ced1 },
            { "darkviolet", 0x9400d3 },      { "deeppink", 0xff1493 },      { "deepskyblue", 0x00bfff },
            { "dimgray", 0x696969 },         { "dimgrey", 0x696969 },       { "dodgerblue", 0x1e90ff },
            { "firebrick", 0xb22222 },       { "floralwhite", 0xfffaf0 },   { "forestgreen", 0x228b22 },
            { "fuchsia", 0xff00ff },         { "gainsboro", 0xdcdcdc },     { "ghostwhite", 0xf8f8ff },
            { "gold", 0xffd700 },            { "goldenrod", 0xdaa520 },     { "gray", 0x808080 },
            { "green", 0x008000 },           { "greenyellow", 0xadff2f },   { "grey", 0x808080 },
            { "honeydew", 0xf0fff0 },        { "hotpink", 0xff69b4 },       { "indianred", 0xcd5c5c },
            { "indigo", 0x4b0082 },          { "ivory", 0xfffff0 },         { "khaki", 0xf0e68c },
            { "lavender", 0xe6e6fa },        { "lavenderblush", 0xfff0f5 }, { "lawngreen", 0x7cfc00 },
            { "lemonchiffon", 0xfffacd },    { "lightblue", 0xadd8e6 },     { "lightcoral", 0xf08080 },
            { "lightcyan", 0xe0ffff },       { "lightgoldenrodyellow", 0xfafad2 }, { "lightgray", 0xd3d3d3 },
            { "lightgreen", 0x90ee90 },      { "lightgrey", 0xd3d3d3 },     { "lightpink", 0xffb6c1 },
            { "lightsalmon", 0xffa07a },     { "lightseagreen", 0x20b2aa }, { "lightskyblue", 0x87cefa },
            { "lightslategray", 0x778899 },  { "lightslategrey", 0x778899 }, { "lightsteelblue", 0xb0c4de },
            { "lightyellow", 0xffffe0 },     { "lime", 0x00ff00 },          { "limegreen", 0x32cd32 },
            { "linen", 0xfaf0e6 },           { "magenta", 0xff00ff },       { "maroon", 0x800000 },
            { "mediumaquamarine", 0x66cdaa }, { "mediumblue", 0x0000cd },   { "mediumorchid", 0xba55d3 },
            { "mediumpurple", 0x9370db },    { "mediumseagreen", 0x3cb371 }, { "mediumslateblue", 0x7b68ee },
            { "mediumspringgreen", 0x00fa9a }, { "mediumturquoise", 0x48d1cc }, { "mediumvioletred", 0xc71585 },
            { "midnightblue", 0x191970 },    { "mintcream", 0xf5fffa },     { "mistyrose", 0xffe4e1 },
            { "moccasin", 0xffe4b5 },        { "navajowhite", 0xffdead },   { "navy", 0x000080 },
            { "oldlace", 0xfdf5e6 },         { "olive", 0x808000 },         { "olivedrab", 0x6b8e23 },
            { "orange", 0xffa500 },          { "orangered", 0xff4500 },     { "orchid", 0xda70d6 },
            { "palegoldenrod", 0xeee8aa },   { "palegreen", 0x98fb98 },     { "paleturquoise", 0xafeeee },
            { "palevioletred", 0xdb7093 },   { "papayawhip", 0xffefd5 },    { "peachpuff", 0xffdab9 },
            { "peru", 0xcd853f },            { "pink", 0xffc0cb },          { "plum", 0xdda0dd },
            { "powderblue", 0xb0e0e6 },      { "purple", 0x800080 },        { "rebeccapurple", 0x663399 },
            { "red", 0xff0000 },             { "rosybrown", 0xbc8f8f },     { "royalblue", 0x4169e1 },
            { "saddlebrown", 0x8b4513 },     { "salmon", 0xfa8072 },        { "sandybrown", 0xf4a460 },
            { "seagreen", 0x2e8b57 },        { "seashell", 0xfff5ee },      { "sienna", 0xa0522d },
            { "silver", 0xc0c0c0 },          { "skyblue", 0x87ceeb },       { "slateblue", 0x6a5acd },
            { "slategray", 0x708090 },       { "slategrey", 0x708090 },     { "snow", 0xfffafa },
            { "springgreen", 0x00ff7f },     { "steelblue", 0x4682b4 },     { "tan", 0xd2b48c },
            { "teal", 0x008080 },            { "thistle", 0xd8bfd8 },       { "tomato", 0xff6347 },
            { "turquoise", 0x40e0d0 },       { "violet", 0xee82ee },        { "wheat", 0xf5deb3 },
            { "white", 0xffffff },           { "whitesmoke", 0xf5f5f5 },    { "yellow", 0xffff00 },
            { "yellowgreen", 0x9acd32 },
        };
        static_assert( std::size( named_colors ) == 148 );

        // rgb() / hsl() の引数: カンマ区切りの 3〜4 個か、空白区切りの 3 個 [ / 不透明度 ](CSS Color 4)
        std::optional<std::vector<std::string_view>> color_channels( std::string_view s, std::string_view name )
        {
            s = trim( s );
            if( !istarts_with( s, name ) )
            {
                return std::nullopt;
            }
            s = trim( s.substr( name.size() ) );
            if( s.size() < 2 || s.front() != '(' || s.back() != ')' )
            {
                return std::nullopt;
            }
            const std::string_view inside = s.substr( 1, s.size() - 2 );
            std::vector<std::string_view> out;
            if( inside.find( ',' ) != std::string_view::npos )
            {
                out = split( inside, ',' );
            }
            else
            {
                const std::size_t slash = inside.find( '/' );
                out = split( inside.substr( 0, slash ), ' ' );
                if( out.size() != 3 )
                {
                    return std::nullopt;
                }
                if( slash != std::string_view::npos )
                {
                    out.push_back( trim( inside.substr( slash + 1 ) ) );
                }
            }
            if( out.size() < 3 || out.size() > 4 || std::ranges::any_of( out, []( std::string_view v ) { return v.empty(); } ) )
            {
                return std::nullopt;
            }
            return out;
        }

        // 数か割合(割合は percent_scale 倍。0〜100% → 0〜percent_scale)
        std::optional<float> number_or_percent( std::string_view s, float percent_scale ) noexcept
        {
            s = trim( s );
            if( s.ends_with( '%' ) )
            {
                const auto v = parse_number( s.substr( 0, s.size() - 1 ) );
                return v ? std::optional<float>( *v * percent_scale / 100.0f ) : std::nullopt;
            }
            return parse_number( s );
        }

        u8 to_channel( float v ) noexcept
        {
            return static_cast<u8>( std::clamp( std::round( v ), 0.0f, 255.0f ) );
        }

        // 不透明度(0〜1 か割合。無ければ 1)
        std::optional<float> alpha_of( const std::vector<std::string_view>& channels ) noexcept
        {
            return channels.size() == 4 ? number_or_percent( channels[ 3 ], 1.0f ) : std::optional<float>( 1.0f );
        }

        // rgb( r, g, b [, a] ) / rgba()(どちらも 3〜4 個。r g b は 0〜255 か割合)
        std::optional<color> parse_rgb( std::string_view s )
        {
            const auto channels = color_channels( s, istarts_with( trim( s ), "rgba" ) ? "rgba" : "rgb" );
            if( !channels )
            {
                return std::nullopt;
            }
            std::array<float, 3> v{};
            for( std::size_t i = 0; i < 3; ++i )
            {
                const auto n = number_or_percent( ( *channels )[ i ], 255.0f );
                if( !n )
                {
                    return std::nullopt;
                }
                v[ i ] = *n;
            }
            const auto a = alpha_of( *channels );
            if( !a )
            {
                return std::nullopt;
            }
            return color{ to_channel( v[ 0 ] ), to_channel( v[ 1 ] ), to_channel( v[ 2 ] ), to_channel( *a * 255.0f ) };
        }

        // hsl( 色相, 彩度%, 明度% [, a] ) / hsla()。色相は角度(単位なしは度)
        std::optional<color> parse_hsl( std::string_view s )
        {
            const auto channels = color_channels( s, istarts_with( trim( s ), "hsla" ) ? "hsla" : "hsl" );
            if( !channels )
            {
                return std::nullopt;
            }
            std::optional<float> hue = parse_number( ( *channels )[ 0 ] );
            if( !hue )
            {
                hue = parse_angle( ( *channels )[ 0 ] );
            }
            const auto saturation = number_or_percent( ( *channels )[ 1 ], 100.0f );
            const auto lightness = number_or_percent( ( *channels )[ 2 ], 100.0f );
            const auto a = alpha_of( *channels );
            if( !hue || !saturation || !lightness || !a )
            {
                return std::nullopt;
            }
            // CSS Color 4 の hsl から sRGB への式
            float h = std::fmod( *hue, 360.0f );
            h = h < 0.0f ? h + 360.0f : h;
            const float sat = std::clamp( *saturation / 100.0f, 0.0f, 1.0f );
            const float light = std::clamp( *lightness / 100.0f, 0.0f, 1.0f );
            const auto channel = [ & ]( float n ) {
                const float k = std::fmod( n + h / 30.0f, 12.0f );
                const float amount = sat * std::min( light, 1.0f - light );
                return ( light - amount * std::max( -1.0f, std::min( { k - 3.0f, 9.0f - k, 1.0f } ) ) ) * 255.0f;
            };
            return color{ to_channel( channel( 0.0f ) ), to_channel( channel( 8.0f ) ), to_channel( channel( 4.0f ) ), to_channel( *a * 255.0f ) };
        }
    }

    // 色: #rgb / #rgba / #rrggbb / #rrggbbaa、rgb() / rgba() / hsl() / hsla()、transparent、名前の色(大文字小文字は区別しない)
    std::optional<color> parse_color( std::string_view s ) noexcept
    {
        s = trim( s );
        if( iequals( s, "transparent" ) )
        {
            return color::transparent();
        }
        for( const named_color& named : named_colors )
        {
            if( iequals( s, named.name ) )
            {
                return color::rgb( named.rgb );
            }
        }
        if( s.starts_with( '#' ) )
        {
            std::string_view hex = s.substr( 1 );
            u32 value = 0;
            const auto [ end, ec ] = std::from_chars( hex.data(), hex.data() + hex.size(), value, 16 );
            if( ec != std::errc() || end != hex.data() + hex.size() )
            {
                return std::nullopt;
            }
            const auto nibble = [ & ]( int shift ) { return static_cast<u32>( ( value >> shift ) & 0xF ) * 0x11; };
            switch( hex.size() )
            {
            case 3: return color::rgba( ( nibble( 8 ) << 24 ) | ( nibble( 4 ) << 16 ) | ( nibble( 0 ) << 8 ) | 0xFF );
            case 4: return color::rgba( ( nibble( 12 ) << 24 ) | ( nibble( 8 ) << 16 ) | ( nibble( 4 ) << 8 ) | nibble( 0 ) );
            case 6: return color::rgb( value );
            case 8: return color::rgba( value );
            default: return std::nullopt;
            }
        }
        if( istarts_with( s, "rgb" ) )
        {
            return parse_rgb( s );
        }
        if( istarts_with( s, "hsl" ) )
        {
            return parse_hsl( s );
        }
        return std::nullopt;
    }

    std::optional<edges_value> parse_edges_with_auto( std::string_view s, bool allow_auto ) noexcept
    {
        const std::vector<std::string_view> parts = split( s, ' ' );
        float v[ 4 ] = {};
        bool a[ 4 ] = {};
        if( parts.empty() || parts.size() > 4 )
        {
            return std::nullopt;
        }
        for( std::size_t i = 0; i < parts.size(); ++i )
        {
            if( allow_auto && iequals( trim( parts[ i ] ), "auto" ) )
            {
                a[ i ] = true;
                continue;
            }
            const auto p = parse_pixels( parts[ i ] );
            if( !p )
            {
                return std::nullopt;
            }
            v[ i ] = *p;
        }
        const edge_indices at = edge_indices::of( parts.size() );
        return edges_value{ edges{ v[ at.left ], v[ at.top ], v[ at.right ], v[ at.bottom ] },
                            edge_flags{ a[ at.left ], a[ at.top ], a[ at.right ], a[ at.bottom ] } };
    }

    std::optional<edges> parse_edges( std::string_view s ) noexcept
    {
        const auto v = parse_edges_with_auto( s, false );
        return v ? std::optional<edges>( v->values ) : std::nullopt;
    }

    std::optional<easing> parse_easing( std::string_view s ) noexcept
    {
        s = trim( s );
        constexpr std::pair<std::string_view, easing> named[] = { { "linear", easing::linear() },
                                                                  { "ease", easing::ease() },
                                                                  { "ease-in", easing::ease_in() },
                                                                  { "ease-out", easing::ease_out() },
                                                                  { "ease-in-out", easing::ease_in_out() } };
        for( const auto& [ name, curve ] : named )
        {
            if( iequals( s, name ) )
            {
                return curve;
            }
        }
        if( auto args = function_arguments( s, "cubic-bezier" ); args && args->size() == 4 )
        {
            float v[ 4 ];
            for( int i = 0; i < 4; ++i )
            {
                const auto n = parse_number( ( *args )[ static_cast<std::size_t>( i ) ] );
                if( !n )
                {
                    return std::nullopt;
                }
                v[ i ] = *n;
            }
            return easing::cubic_bezier( v[ 0 ], v[ 1 ], v[ 2 ], v[ 3 ] );
        }
        return std::nullopt;
    }

    std::optional<float> parse_fraction( std::string_view s ) noexcept
    {
        s = trim( s );
        if( s.ends_with( '%' ) )
        {
            const auto v = parse_number( s.substr( 0, s.size() - 1 ) );
            return v ? std::optional<float>( *v / 100.0f ) : std::nullopt;
        }
        return parse_number( s );
    }

    std::optional<bool> parse_bool( std::string_view s ) noexcept
    {
        s = trim( s );
        if( iequals( s, "true" ) )
        {
            return true;
        }
        if( iequals( s, "false" ) )
        {
            return false;
        }
        return std::nullopt;
    }

    // 角度: 12deg / 0.5turn / 1.2rad / 100grad(0 は単位なしでもよい。CSS と同じ)。度で返す
    std::optional<float> parse_angle( std::string_view text )
    {
        text = trim( text );
        constexpr std::pair<std::string_view, float> units[] = { { "deg", 1.0f }, { "turn", 360.0f }, { "grad", 0.9f }, { "rad", 57.29577951308232f } };
        for( const auto& [ unit, factor ] : units )
        {
            if( iends_with( text, unit ) )
            {
                const auto n = parse_number( text.substr( 0, text.size() - unit.size() ) );
                return n ? std::optional<float>( *n * factor ) : std::nullopt;
            }
        }
        const auto n = parse_number( text );
        return n && *n == 0.0f ? std::optional<float>( 0.0f ) : std::nullopt;
    }

    namespace
    {
        // グリッドのトラックの大きさ1つ: 100px / 20% / 1fr / auto / min-content / max-content
        std::optional<grid_size> parse_grid_size( std::string_view s ) noexcept
        {
            s = trim( s );
            if( s == "auto" )
            {
                return grid_size::automatic();
            }
            if( s == "min-content" )
            {
                return grid_size::min_content();
            }
            if( s == "max-content" )
            {
                return grid_size::max_content();
            }
            if( s.ends_with( "fr" ) )
            {
                const auto v = parse_number( s.substr( 0, s.size() - 2 ) );
                return v && *v >= 0.0f ? std::optional<grid_size>( grid_size::fr( *v ) ) : std::nullopt;
            }
            if( s.ends_with( '%' ) )
            {
                const auto v = parse_number( s.substr( 0, s.size() - 1 ) );
                return v ? std::optional<grid_size>( grid_size::percent( *v ) ) : std::nullopt;
            }
            const auto v = parse_pixels( s );
            return v && *v >= 0.0f ? std::optional<grid_size>( grid_size::px( *v ) ) : std::nullopt;
        }

        // トラック1本: 大きさ か minmax( 最小, 最大 )(最小に fr は書けない)
        std::optional<grid_track> parse_grid_track( std::string_view s )
        {
            s = trim( s );
            if( const auto args = function_arguments( s, "minmax" ) )
            {
                if( args->size() != 2 )
                {
                    return std::nullopt;
                }
                const auto lo = parse_grid_size( ( *args )[ 0 ] );
                const auto hi = parse_grid_size( ( *args )[ 1 ] );
                if( !lo || !hi || lo->kind == grid_size::unit::fraction )
                {
                    return std::nullopt;
                }
                return grid_track::minmax( *lo, *hi );
            }
            const auto size = parse_grid_size( s );
            return size ? std::optional<grid_track>( grid_track::of( *size ) ) : std::nullopt;
        }

        // 線の番号(負は終わりから)と span: "auto" / "3" / "-1" / "span 2"
        bool parse_grid_line( std::string_view s, i16& line, u16& span )
        {
            s = trim( s );
            if( s == "auto" )
            {
                return true;
            }
            if( s.starts_with( "span" ) )
            {
                const auto n = parse_number( s.substr( 4 ) );
                if( !n || *n < 1.0f || *n > 1000.0f || *n != std::floor( *n ) )
                {
                    return false;
                }
                span = static_cast<u16>( *n );
                return true;
            }
            const auto n = parse_number( s );
            if( !n || *n == 0.0f || std::abs( *n ) > 1000.0f || *n != std::floor( *n ) )
            {
                return false;
            }
            line = static_cast<i16>( *n );
            return true;
        }
    }

    // トラックの並び。allow_repeat なら repeat( 数, … ) と repeat( auto-fill / auto-fit, … )(自動は1つだけ)も
    std::optional<grid_template> parse_grid_tracks( std::string_view value, bool allow_repeat )
    {
        value = trim( value );
        if( value == "none" )
        {
            return grid_template();
        }
        std::vector<grid_track> before;
        std::vector<grid_track> repeated;
        std::vector<grid_track> after;
        grid_repeat repeat = grid_repeat::none;
        for( const std::string_view part : split( value, ' ' ) )
        {
            std::vector<grid_track>& out = repeat == grid_repeat::none ? before : after;
            if( const auto args = function_arguments( part, "repeat" ); args && allow_repeat )
            {
                if( args->size() != 2 )
                {
                    return std::nullopt;
                }
                std::vector<grid_track> group;
                for( const std::string_view t : split( ( *args )[ 1 ], ' ' ) )
                {
                    const auto track = parse_grid_track( t );
                    if( !track )
                    {
                        return std::nullopt;
                    }
                    group.push_back( *track );
                }
                if( group.empty() )
                {
                    return std::nullopt;
                }
                const std::string_view count = trim( ( *args )[ 0 ] );
                if( count == "auto-fill" || count == "auto-fit" )
                {
                    if( repeat != grid_repeat::none )
                    {
                        return std::nullopt;   // 自動の繰り返しは1つだけ
                    }
                    repeat = count == "auto-fill" ? grid_repeat::fill : grid_repeat::fit;
                    repeated = std::move( group );
                    continue;
                }
                const auto n = parse_number( count );
                if( !n || *n < 1.0f || *n > 1000.0f || *n != std::floor( *n ) )
                {
                    return std::nullopt;
                }
                for( int i = 0; i < static_cast<int>( *n ); ++i )
                {
                    out.insert( out.end(), group.begin(), group.end() );
                }
                continue;
            }
            const auto track = parse_grid_track( part );
            if( !track )
            {
                return std::nullopt;
            }
            out.push_back( *track );
        }
        if( repeat == grid_repeat::none )
        {
            return grid_template( std::move( before ) );
        }
        return grid_template( std::move( before ), repeat, std::move( repeated ), std::move( after ) );
    }

    // grid-column / grid-row: 始まり [ / 終わり ](どちらも auto・線の番号・span n)
    std::optional<grid_placement> parse_grid_placement( std::string_view value )
    {
        const std::vector<std::string_view> parts = split( value, '/' );
        if( parts.empty() || parts.size() > 2 )
        {
            return std::nullopt;
        }
        grid_placement p;
        u16 start_span = 0;
        if( !parse_grid_line( parts[ 0 ], p.start, start_span ) )
        {
            return std::nullopt;
        }
        u16 end_span = 0;
        if( parts.size() == 2 && !parse_grid_line( parts[ 1 ], p.end, end_span ) )
        {
            return std::nullopt;
        }
        if( start_span > 0 && end_span > 0 )
        {
            return std::nullopt;
        }
        p.span = std::max<u16>( { start_span, end_span, 1 } );
        if( start_span > 0 && p.end == 0 && parts.size() == 1 )
        {
            return p;   // span n: 自動で置く
        }
        if( start_span > 0 && p.end != 0 )
        {
            p.start = 0;   // span n / 終わり: 終わりから数える
        }
        if( end_span > 0 && p.start != 0 )
        {
            p.end = 0;   // 始まり / span n
        }
        return p;
    }
}
