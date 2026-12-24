// 宣言を読む: 要素の見え方(枠線・角の丸み・影・後ろのぼかし・不透明度・重なりの順・カーソルなど)と画像の置き方

#include "ui/style_declarations.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ne::ui::detail
{
    namespace
    {
        constexpr keyword<platform::cursor_shape> cursor_keywords[] = {
            { "default", platform::cursor_shape::arrow },
            { "auto", platform::cursor_shape::arrow },
            { "pointer", platform::cursor_shape::hand },
            { "text", platform::cursor_shape::text },
            { "move", platform::cursor_shape::move },
            { "ew-resize", platform::cursor_shape::resize_horizontal },
            { "e-resize", platform::cursor_shape::resize_horizontal },
            { "w-resize", platform::cursor_shape::resize_horizontal },
            { "ns-resize", platform::cursor_shape::resize_vertical },
            { "n-resize", platform::cursor_shape::resize_vertical },
            { "s-resize", platform::cursor_shape::resize_vertical },
            { "nwse-resize", platform::cursor_shape::resize_diagonal },
            { "nw-resize", platform::cursor_shape::resize_diagonal },
            { "se-resize", platform::cursor_shape::resize_diagonal },
            { "nesw-resize", platform::cursor_shape::resize_antidiagonal },
            { "ne-resize", platform::cursor_shape::resize_antidiagonal },
            { "sw-resize", platform::cursor_shape::resize_antidiagonal },
            { "not-allowed", platform::cursor_shape::not_allowed },
            { "none", platform::cursor_shape::hidden },
        };

        constexpr keyword<bool> pointer_events_keywords[] = { { "auto", true }, { "none", false } };

        constexpr keyword<object_fit> object_fit_keywords[] = { { "fill", object_fit::fill },
                                                               { "contain", object_fit::contain },
                                                               { "cover", object_fit::cover },
                                                               { "none", object_fit::none },
                                                               { "scale-down", object_fit::scale_down } };

        // collapse は表の行・列のほかでは hidden と同じ(CSS)
        constexpr keyword<bool> visibility_keywords[] = { { "visible", true }, { "hidden", false }, { "collapse", false } };

        constexpr std::string_view border_style_names[] = { "none", "hidden", "solid" };

        // z-index: auto(0 と同じ)か整数
        std::optional<int> parse_z_index( std::string_view s ) noexcept
        {
            if( iequals( trim( s ), "auto" ) )
            {
                return 0;
            }
            const auto v = parse_number( s );
            return v && *v == std::floor( *v ) && std::abs( *v ) <= 1.0e6f ? std::optional<int>( static_cast<int>( *v ) ) : std::nullopt;
        }

        // caret-color・selection-color: auto か色
        std::optional<auto_color> parse_auto_color( std::string_view s ) noexcept
        {
            if( iequals( trim( s ), "auto" ) )
            {
                return auto_color{};
            }
            const auto c = parse_color( s );
            return c ? std::optional( auto_color{ .fixed = c } ) : std::nullopt;
        }

        // border-radius: 1〜4 個
        bool apply_border_radius( style_patch& patch, std::string_view value, style_notes& notes )
        {
            if( value.find( '/' ) != std::string_view::npos )
            {
                notes.push_back( unsupported( "border-radius の / (楕円の角。角は円だけ)" ) );
                return false;
            }
            const std::vector<std::string_view> parts = split( value, ' ' );
            float v[ 4 ] = {};
            if( parts.empty() || parts.size() > 4 )
            {
                return false;
            }
            for( std::size_t i = 0; i < parts.size(); ++i )
            {
                const auto p = parse_pixels( parts[ i ] );
                if( !p )
                {
                    return false;
                }
                v[ i ] = *p;
            }
            // CSS: 左上 右上 右下 左下(2 個なら 左上と右下 / 右上と左下、3 個なら 左上 / 右上と左下 / 右下)
            corner_radii r;
            switch( parts.size() )
            {
            case 1: r = corner_radii::all( v[ 0 ] ); break;
            case 2: r = { v[ 0 ], v[ 1 ], v[ 0 ], v[ 1 ] }; break;
            case 3: r = { v[ 0 ], v[ 1 ], v[ 2 ], v[ 1 ] }; break;
            default: r = { v[ 0 ], v[ 1 ], v[ 2 ], v[ 3 ] }; break;
            }
            patch.radius( r );
            return true;
        }

        // 辺(上 0・右 1・下 2・左 3)の枠線の太さ・色を書く
        void set_border_width( style_patch& patch, std::size_t side, float width )
        {
            switch( side )
            {
            case 0: patch.border_top_width( width ); break;
            case 1: patch.border_right_width( width ); break;
            case 2: patch.border_bottom_width( width ); break;
            default: patch.border_left_width( width ); break;
            }
        }

        void set_border_color( style_patch& patch, std::size_t side, const color& c )
        {
            switch( side )
            {
            case 0: patch.border_top_color( c ); break;
            case 1: patch.border_right_color( c ); break;
            case 2: patch.border_bottom_color( c ); break;
            default: patch.border_left_color( c ); break;
            }
        }

        // 枠線の太さ 1 つ: 長さ(負は不可)か thin(1px)/ medium(3px)/ thick(5px)
        std::optional<float> parse_border_width_value( std::string_view s ) noexcept
        {
            s = trim( s );
            constexpr std::pair<std::string_view, float> named[] = { { "thin", 1.0f }, { "medium", 3.0f }, { "thick", 5.0f } };
            for( const auto& [ name, width ] : named )
            {
                if( iequals( s, name ) )
                {
                    return width;
                }
            }
            const auto width = parse_pixels( s );
            return width && *width >= 0.0f ? width : std::nullopt;
        }

        // 線の種類: none / hidden(描かない)、solid、それ以外の CSS の種類(破線などは描けないので solid で描く)
        enum class border_line : u8
        {
            none,
            solid,
            other,
        };

        std::optional<border_line> parse_border_line( std::string_view s ) noexcept
        {
            s = trim( s );
            if( iequals( s, "none" ) || iequals( s, "hidden" ) )
            {
                return border_line::none;
            }
            if( iequals( s, "solid" ) )
            {
                return border_line::solid;
            }
            constexpr std::string_view others[] = { "dashed", "dotted", "double", "groove", "ridge", "inset", "outset" };
            const bool other = std::ranges::any_of( others, [ & ]( std::string_view o ) { return iequals( s, o ); } );
            return other ? std::optional<border_line>( border_line::other ) : std::nullopt;
        }

        void note_border_line( std::string_view word, style_notes& notes )
        {
            notes.push_back( unsupported( std::format( "線の種類 {}(solid で描く)", trim( word ) ) ) );
        }

        // border / border-top など: 太さ・線の種類・色(順は問わず、どれも省ける。CSS と同じ)。
        // 線の種類が none / hidden なら太さ 0。線の種類を省いて太さを書いたら solid(nss の書き方。CSS は none で描かない)。
        // 太さを省いたら、線の種類を書いていれば medium(3px)、書いていなければ 0。色を省いたら色は変えない
        struct border_value
        {
            float width = 0.0f;
            std::optional<color> fill;
        };

        std::optional<border_value> parse_border_side( std::string_view value, style_notes& notes )
        {
            const std::vector<std::string_view> parts = split( value, ' ' );
            if( parts.empty() || parts.size() > 3 )
            {
                return std::nullopt;
            }
            std::optional<float> width;
            std::optional<border_line> line;
            std::optional<color> fill;
            std::string_view line_word;
            for( const std::string_view part : parts )
            {
                if( const auto w = parse_border_width_value( part ); w && !width )
                {
                    width = w;
                }
                else if( const auto l = parse_border_line( part ); l && !line )
                {
                    line = l;
                    line_word = part;
                }
                else if( const auto c = parse_color( part ); c && !fill )
                {
                    fill = c;
                }
                else
                {
                    return std::nullopt;
                }
            }
            border_value out{ .fill = fill };
            if( line == border_line::none )
            {
                out.width = 0.0f;
            }
            else
            {
                out.width = width ? *width : line ? 3.0f : 0.0f;
            }
            if( line == border_line::other )
            {
                note_border_line( line_word, notes );
            }
            if( out.width > 0.0f && !fill )
            {
                notes.push_back( unsupported( "枠線の色の省略(currentColor。色は変えない。色を書く)" ) );
            }
            return out;
        }

        // border: 4 辺
        bool apply_border( style_patch& patch, std::string_view value, style_notes& notes )
        {
            const auto side = parse_border_side( value, notes );
            if( !side )
            {
                return false;
            }
            patch.border_width( side->width );
            if( side->fill )
            {
                patch.border_color( *side->fill );
            }
            return true;
        }

        // border-top など: その辺(番号は 上 0・右 1・下 2・左 3)
        template <std::size_t side>
        bool apply_border_side( style_patch& patch, std::string_view value, style_notes& notes )
        {
            const auto parsed = parse_border_side( value, notes );
            if( !parsed )
            {
                return false;
            }
            set_border_width( patch, side, parsed->width );
            if( parsed->fill )
            {
                set_border_color( patch, side, *parsed->fill );
            }
            return true;
        }

        template <std::size_t side>
        bool apply_border_side_width( style_patch& patch, std::string_view value, style_notes& )
        {
            const auto width = parse_border_width_value( value );
            if( !width )
            {
                return false;
            }
            set_border_width( patch, side, *width );
            return true;
        }

        template <std::size_t side>
        bool apply_border_side_color( style_patch& patch, std::string_view value, style_notes& )
        {
            const auto c = parse_color( value );
            if( !c )
            {
                return false;
            }
            set_border_color( patch, side, *c );
            return true;
        }

        // 1〜4 個の値を上 右 下 左に配る(CSS と同じ省き方)
        template <class T>
        std::array<T, 4> four_sides( const std::vector<T>& v )
        {
            switch( v.size() )
            {
            case 1: return { v[ 0 ], v[ 0 ], v[ 0 ], v[ 0 ] };
            case 2: return { v[ 0 ], v[ 1 ], v[ 0 ], v[ 1 ] };
            case 3: return { v[ 0 ], v[ 1 ], v[ 2 ], v[ 1 ] };
            default: return { v[ 0 ], v[ 1 ], v[ 2 ], v[ 3 ] };
            }
        }

        // border-width: 1〜4 個(上 右 下 左)
        bool apply_border_width( style_patch& patch, std::string_view value, style_notes& )
        {
            const std::vector<std::string_view> parts = split( value, ' ' );
            if( parts.empty() || parts.size() > 4 )
            {
                return false;
            }
            std::vector<float> widths;
            for( const std::string_view part : parts )
            {
                const auto w = parse_border_width_value( part );
                if( !w )
                {
                    return false;
                }
                widths.push_back( *w );
            }
            const std::array<float, 4> w = four_sides( widths );
            patch.border_top_width( w[ 0 ] ).border_right_width( w[ 1 ] ).border_bottom_width( w[ 2 ] ).border_left_width( w[ 3 ] );
            return true;
        }

        // border-color: 1〜4 個(上 右 下 左)
        bool apply_border_color( style_patch& patch, std::string_view value, style_notes& )
        {
            const std::vector<std::string_view> parts = split( value, ' ' );
            if( parts.empty() || parts.size() > 4 )
            {
                return false;
            }
            std::vector<color> colors;
            for( const std::string_view part : parts )
            {
                const auto parsed = parse_color( part );
                if( !parsed )
                {
                    return false;
                }
                colors.push_back( *parsed );
            }
            const std::array<color, 4> c = four_sides( colors );
            patch.border_top_color( c[ 0 ] ).border_right_color( c[ 1 ] ).border_bottom_color( c[ 2 ] ).border_left_color( c[ 3 ] );
            return true;
        }

        // border-style: 1〜4 個(上 右 下 左)。none / hidden の辺は太さ 0、solid はそのまま、ほかの種類は solid で描く
        bool apply_border_style( style_patch& patch, std::string_view value, style_notes& notes )
        {
            const std::vector<std::string_view> parts = split( value, ' ' );
            if( parts.empty() || parts.size() > 4 )
            {
                return false;
            }
            std::vector<border_line> lines;
            for( const std::string_view part : parts )
            {
                const auto l = parse_border_line( part );
                if( !l )
                {
                    return false;
                }
                if( *l == border_line::other )
                {
                    note_border_line( part, notes );
                }
                lines.push_back( *l );
            }
            const std::array<border_line, 4> l = four_sides( lines );
            for( std::size_t side = 0; side < 4; ++side )
            {
                if( l[ side ] == border_line::none )
                {
                    set_border_width( patch, side, 0.0f );
                }
            }
            return true;
        }

        // border-top-style など(その辺)
        template <std::size_t side>
        bool apply_border_side_style( style_patch& patch, std::string_view value, style_notes& notes )
        {
            const auto l = parse_border_line( value );
            if( !l )
            {
                return false;
            }
            if( *l == border_line::none )
            {
                set_border_width( patch, side, 0.0f );
            }
            else if( *l == border_line::other )
            {
                note_border_line( value, notes );
            }
            return true;
        }

        // 影 1 つ: [inset] x y [ぼかし [広げる]] 色(inset と色は前でも後でもよい)。色が無ければ missing_color にマークを付ける
        std::optional<shadow_style> parse_shadow( std::string_view item, bool& missing_color )
        {
            std::vector<float> lengths;
            std::optional<color> fill;
            bool inset = false;
            bool lengths_done = false;
            for( const std::string_view part : split( item, ' ' ) )
            {
                if( iequals( part, "inset" ) && !inset )
                {
                    inset = true;
                    lengths_done = !lengths.empty();
                }
                else if( const auto p = parse_pixels( part ); p && !lengths_done && lengths.size() < 4 )
                {
                    lengths.push_back( *p );
                }
                else if( const auto c = parse_color( part ); c && !fill )
                {
                    fill = c;
                    lengths_done = !lengths.empty();
                }
                else
                {
                    return std::nullopt;
                }
            }
            if( lengths.size() < 2 || ( lengths.size() >= 3 && lengths[ 2 ] < 0.0f ) )
            {
                return std::nullopt;
            }
            if( !fill )
            {
                missing_color = true;
                return std::nullopt;
            }
            lengths.resize( 4, 0.0f );
            return shadow_style{ .shadow = *fill, .offset = glm::vec2( lengths[ 0 ], lengths[ 1 ] ), .blur = lengths[ 2 ], .spread = lengths[ 3 ], .inset = inset };
        }

        // box-shadow: none か 影, …(前のものほど手前)
        bool apply_box_shadow( style_patch& patch, std::string_view value, style_notes& notes )
        {
            std::vector<shadow_style> shadows;
            if( !iequals( trim( value ), "none" ) )
            {
                for( const std::string_view item : split( value, ',' ) )
                {
                    bool missing_color = false;
                    const std::optional<shadow_style> s = parse_shadow( item, missing_color );
                    if( missing_color )
                    {
                        notes.push_back( unsupported( "影の色の省略(currentColor。色を書く)" ) );
                    }
                    if( !s )
                    {
                        return false;
                    }
                    shadows.push_back( *s );
                }
            }
            patch.shadow( std::move( shadows ) );
            return true;
        }

        // backdrop-filter: none か、blur( 長さ ) brightness( 倍率 ) saturate( 倍率 ) grayscale( 0〜1 ) を空白で並べたもの。
        // どれも順を入れ替えても同じ結果になるので、種類ごとに 1 つの値にまとめる
        bool apply_backdrop_filter( style_patch& patch, std::string_view value, style_notes& )
        {
            backdrop_style out;
            if( iequals( trim( value ), "none" ) )
            {
                patch.backdrop_filter( out );
                return true;
            }
            const std::vector<std::string_view> items = split( value, ' ' );
            for( const std::string_view item : items )
            {
                const std::string_view name = trim( item.substr( 0, item.find( '(' ) ) );
                const auto args = function_arguments( item, name );
                if( !args || args->size() > 1 )
                {
                    return false;
                }
                const bool omitted = args->empty() || trim( args->front() ).empty();
                if( iequals( name, "blur" ) )
                {
                    const std::optional<float> sigma = omitted ? 0.0f : parse_pixels( args->front() );
                    if( !sigma || *sigma < 0.0f )
                    {
                        return false;
                    }
                    out.blur = glm::length( glm::vec2( out.blur, *sigma ) );   // ぼかしを重ねると分散の和
                    continue;
                }
                const std::optional<float> amount = omitted ? 1.0f : parse_fraction( args->front() );
                if( !amount || *amount < 0.0f )
                {
                    return false;
                }
                if( iequals( name, "brightness" ) )
                {
                    out.brightness *= *amount;
                }
                else if( iequals( name, "saturate" ) )
                {
                    out.saturation *= *amount;
                }
                else if( iequals( name, "grayscale" ) )
                {
                    out.saturation *= 1.0f - std::min( *amount, 1.0f );
                }
                else
                {
                    return false;
                }
            }
            patch.backdrop_filter( out );
            return !items.empty();
        }

        using P = style_patch;
        using K = style_value_kind;
        constexpr property_parser parsers[] = {
            { "border-radius", apply_border_radius, "0", K::length },
            { "border-width", apply_border_width, "0", K::length },
            { "border-color", apply_border_color, "transparent", K::color },
            { "border-style", apply_border_style, "none", K::keyword, border_style_names },
            { "border", apply_border, "0 transparent", K::other },
            { "border-top", apply_border_side<0>, "0 transparent", K::other },
            { "border-right", apply_border_side<1>, "0 transparent", K::other },
            { "border-bottom", apply_border_side<2>, "0 transparent", K::other },
            { "border-left", apply_border_side<3>, "0 transparent", K::other },
            { "border-top-width", apply_border_side_width<0>, "0", K::length },
            { "border-right-width", apply_border_side_width<1>, "0", K::length },
            { "border-bottom-width", apply_border_side_width<2>, "0", K::length },
            { "border-left-width", apply_border_side_width<3>, "0", K::length },
            { "border-top-color", apply_border_side_color<0>, "transparent", K::color },
            { "border-right-color", apply_border_side_color<1>, "transparent", K::color },
            { "border-bottom-color", apply_border_side_color<2>, "transparent", K::color },
            { "border-left-color", apply_border_side_color<3>, "transparent", K::color },
            { "border-top-style", apply_border_side_style<0>, "none", K::keyword, border_style_names },
            { "border-right-style", apply_border_side_style<1>, "none", K::keyword, border_style_names },
            { "border-bottom-style", apply_border_side_style<2>, "none", K::keyword, border_style_names },
            { "border-left-style", apply_border_side_style<3>, "none", K::keyword, border_style_names },
            { "box-shadow", apply_box_shadow, "none", K::other },
            { "backdrop-filter", apply_backdrop_filter, "none", K::other },
            { "opacity", assign<parse_fraction, &P::opacity>, "1", K::number },
            { "z-index", assign<parse_z_index, &P::z_index>, "auto", K::number },
            { "visibility", assign_keyword<visibility_keywords, &P::visible>, "visible", K::keyword, keyword_names<visibility_keywords> },
            { "color", assign<parse_color, &P::text_color>, "transparent", K::color },
            { "caret-color", assign<parse_auto_color, &P::caret_color>, "auto", K::color },
            { "selection-color", assign<parse_auto_color, &P::selection_color>, "auto", K::color },
            { "cursor", assign_keyword<cursor_keywords, &P::cursor>, "auto", K::keyword, keyword_names<cursor_keywords> },
            { "pointer-events", assign_keyword<pointer_events_keywords, &P::hit_testable>, "auto", K::keyword, keyword_names<pointer_events_keywords> },
            { "focusable", assign<parse_bool, &P::focusable>, "false", K::keyword, bool_names },
            { "draggable", assign<parse_bool, &P::draggable>, "false", K::keyword, bool_names },
            { "object-fit", assign_keyword<object_fit_keywords, &P::object_fit>, "fill", K::keyword, keyword_names<object_fit_keywords> },
            { "object-position", apply_position<&P::object_position>, "50% 50%", K::other },
        };
    }

    std::span<const property_parser> box_parsers() noexcept
    {
        return parsers;
    }
}
