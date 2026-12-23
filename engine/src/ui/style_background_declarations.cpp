// 宣言を読む: 背景(色・画像・グラデーション)と画像の枠(border-image)

#include "ui/style_declarations.h"

#include <algorithm>
#include <array>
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
        // 括弧の外の separator(/ など)を、前後の空白が無くても 1 つの語に分ける
        std::vector<std::string_view> split_words( std::string_view value, char separator )
        {
            std::vector<std::string_view> out;
            for( const std::string_view word : split( value, ' ' ) )
            {
                int depth = 0;
                std::size_t begin = 0;
                for( std::size_t i = 0; i < word.size(); ++i )
                {
                    depth += word[ i ] == '(' ? 1 : word[ i ] == ')' ? -1 : 0;
                    if( depth == 0 && word[ i ] == separator )
                    {
                        if( i > begin )
                        {
                            out.push_back( word.substr( begin, i - begin ) );
                        }
                        out.push_back( word.substr( i, 1 ) );
                        begin = i + 1;
                    }
                }
                if( begin < word.size() )
                {
                    out.push_back( word.substr( begin ) );
                }
            }
            return out;
        }

        bool apply_background_color( style_patch& patch, std::string_view value, style_notes& )
        {
            if( const auto c = parse_color( value ) )
            {
                patch.background( *c ).gradient( std::nullopt );
                return true;
            }
            return false;
        }

        // linear-gradient の向き: 角度(deg / turn / rad / grad)か to 辺 [辺]
        bool parse_linear_direction( std::string_view s, gradient_style& out )
        {
            s = trim( s );
            if( !istarts_with( s, "to " ) )
            {
                const auto angle = parse_angle( s );
                out.angle = angle.value_or( out.angle );
                return angle.has_value();
            }
            glm::vec2 toward( 0.0f );   // 右・下が 1
            const std::vector<std::string_view> sides = split( s.substr( 3 ), ' ' );
            if( sides.empty() || sides.size() > 2 )
            {
                return false;
            }
            for( const std::string_view side : sides )
            {
                const bool x = iequals( side, "left" ) || iequals( side, "right" );
                if( !x && !iequals( side, "top" ) && !iequals( side, "bottom" ) )
                {
                    return false;
                }
                float& axis = x ? toward.x : toward.y;
                if( axis != 0.0f )
                {
                    return false;   // 同じ軸を 2 回
                }
                axis = iequals( side, "right" ) || iequals( side, "bottom" ) ? 1.0f : -1.0f;
            }
            const float degrees = glm::degrees( std::atan2( toward.x, -toward.y ) );   // 0 = 上へ、90 = 右へ(時計回り)
            out.angle = degrees < 0.0f ? degrees + 360.0f : degrees;
            out.corner = toward.x != 0.0f && toward.y != 0.0f ? toward : glm::vec2( 0.0f );
            return true;
        }

        // words の at の後の位置(円の中心)。at が無ければ何もしない。words は at の前だけにする
        bool take_center( std::vector<std::string_view>& words, gradient_style& out, style_notes& notes )
        {
            const auto at = std::ranges::find_if( words, []( std::string_view w ) { return iequals( w, "at" ); } );
            if( at == words.end() )
            {
                return true;
            }
            const auto center = parse_position( { at + 1, words.end() }, notes );
            words.erase( at, words.end() );
            out.center = center.value_or( out.center );
            return center.has_value();
        }

        // radial-gradient の形: [circle / ellipse] [大きさの言葉 / 半径 / 横の半径 縦の半径] [at 位置](形と大きさは順を問わない)
        bool parse_radial_shape( std::string_view s, gradient_style& out, style_notes& notes )
        {
            constexpr keyword<gradient_style::extent> extents[] = { { "farthest-corner", gradient_style::extent::farthest_corner },
                                                                    { "closest-corner", gradient_style::extent::closest_corner },
                                                                    { "farthest-side", gradient_style::extent::farthest_side },
                                                                    { "closest-side", gradient_style::extent::closest_side } };
            std::vector<std::string_view> words = split( s, ' ' );
            if( words.empty() || !take_center( words, out, notes ) )
            {
                return false;
            }
            bool shaped = false;
            bool ellipse = false;
            bool sized = false;
            std::vector<offset_length> lengths;
            for( const std::string_view w : words )
            {
                if( !shaped && ( iequals( w, "circle" ) || iequals( w, "ellipse" ) ) )
                {
                    shaped = true;
                    ellipse = iequals( w, "ellipse" );
                    out.circle = !ellipse;
                }
                else if( const auto e = parse_keyword( w, extents ); e && !sized && lengths.empty() )
                {
                    out.size = *e;
                    sized = true;
                }
                else if( const auto l = parse_offset( w ); l && !sized && lengths.size() < 2 && l->pixels >= 0.0f && l->ratio >= 0.0f )
                {
                    lengths.push_back( *l );
                }
                else
                {
                    return false;
                }
            }
            if( lengths.empty() )
            {
                return true;
            }
            // 長さ 1 つは円(割合は書けない)、2 つは楕円
            if( lengths.size() == 1 ? ellipse || lengths[ 0 ].ratio != 0.0f : out.circle )
            {
                return false;
            }
            out.circle = lengths.size() == 1;
            out.size = gradient_style::extent::lengths;
            out.radius = { lengths.front(), lengths.back() };
            return true;
        }

        // conic-gradient の形: [from 角度] [at 位置]
        bool parse_conic_shape( std::string_view s, gradient_style& out, style_notes& notes )
        {
            std::vector<std::string_view> words = split( s, ' ' );
            if( words.empty() || !take_center( words, out, notes ) )
            {
                return false;
            }
            if( words.empty() )
            {
                return true;
            }
            const auto angle = words.size() == 2 && iequals( words[ 0 ], "from" ) ? parse_angle( words[ 1 ] ) : std::nullopt;
            out.angle = angle.value_or( out.angle );
            return angle.has_value();
        }

        // 色 [位置 [位置]](位置は長さか割合。conic では角度か割合。2 つなら同じ色を 2 か所に置く)
        bool parse_gradient_stop( std::string_view s, gradient_style& out )
        {
            std::optional<color> fill;
            std::vector<offset_length> positions;
            for( const std::string_view w : split( s, ' ' ) )
            {
                const bool conic = out.kind == gradient_style::shape::conic && !w.ends_with( '%' );
                if( const auto c = parse_color( w ); c && !fill )
                {
                    fill = c;
                    continue;
                }
                const std::optional<float> angle = conic ? parse_angle( w ) : std::nullopt;
                const std::optional<offset_length> position = !conic ? parse_offset( w ) : angle ? std::optional( offset_length::percent( *angle / 3.6f ) ) : std::nullopt;
                if( !position || positions.size() == 2 )
                {
                    return false;
                }
                positions.push_back( *position );
            }
            if( !fill )
            {
                return false;
            }
            if( positions.empty() )
            {
                out.stops.push_back( { .fill = *fill, .position = {} } );
            }
            for( const offset_length& p : positions )
            {
                out.stops.push_back( { .fill = *fill, .position = p } );
            }
            return true;
        }

        // linear-gradient( [向き,] 色, 色, … )・radial-gradient( [形,] … )・conic-gradient( [形,] … )と、repeating- の付いたもの
        std::optional<gradient_style> parse_gradient( std::string_view value, style_notes& notes )
        {
            struct function
            {
                std::string_view name;
                gradient_style::shape kind;
            };
            constexpr function functions[] = { { "linear-gradient", gradient_style::shape::linear },
                                               { "radial-gradient", gradient_style::shape::radial },
                                               { "conic-gradient", gradient_style::shape::conic } };
            constexpr std::string_view repeating = "repeating-";
            value = trim( value );
            gradient_style out;
            out.repeating = istarts_with( value, repeating );
            value.remove_prefix( out.repeating ? repeating.size() : 0 );
            std::optional<std::vector<std::string_view>> args;
            for( const function& f : functions )
            {
                if( ( args = function_arguments( value, f.name ) ) )
                {
                    out.kind = f.kind;
                    break;
                }
            }
            if( !args || args->empty() )
            {
                return std::nullopt;
            }
            out.angle = out.kind == gradient_style::shape::conic ? 0.0f : 180.0f;
            // 最初の引数は、色として読めなければ向き・形
            if( !parse_gradient_stop( args->front(), out ) )
            {
                const std::vector<std::string_view> words = split( args->front(), ' ' );
                if( std::ranges::any_of( words, []( std::string_view w ) { return iequals( w, "in" ); } ) )
                {
                    notes.push_back( unsupported( "グラデーションの色空間の指定 in …(sRGB のまま混ぜる)" ) );
                    return std::nullopt;
                }
                const bool shaped = out.kind == gradient_style::shape::linear   ? parse_linear_direction( args->front(), out )
                                    : out.kind == gradient_style::shape::radial ? parse_radial_shape( args->front(), out, notes )
                                                                                : parse_conic_shape( args->front(), out, notes );
                if( !shaped )
                {
                    return std::nullopt;
                }
            }
            for( const std::string_view arg : std::span( *args ).subspan( 1 ) )
            {
                if( !parse_gradient_stop( arg, out ) )
                {
                    if( parse_offset( arg ) )
                    {
                        notes.push_back( unsupported( "グラデーションの色と色の間の位置だけの指定(色を足して書く)" ) );
                    }
                    return std::nullopt;
                }
            }
            return out.stops.size() >= 2 ? std::optional( std::move( out ) ) : std::nullopt;
        }

        // background-image: none / url( パス ) / グラデーション。描くのはどれか 1 つ
        bool apply_background_image( style_patch& patch, std::string_view value, style_notes& notes )
        {
            if( split( value, ',' ).size() > 1 )
            {
                notes.push_back( unsupported( "背景の画像を重ねること(1 つだけ)" ) );
                return false;
            }
            if( iequals( trim( value ), "none" ) )
            {
                patch.background_image( {} ).gradient( std::nullopt );
                return true;
            }
            if( const auto path = parse_url( value ) )
            {
                patch.background_image( image_name( *path ) ).gradient( std::nullopt );
                return true;
            }
            if( auto gradient = parse_gradient( value, notes ) )
            {
                patch.background_image( {} ).gradient( std::move( gradient ) );
                return true;
            }
            return false;
        }

        // background-size: cover / contain / 幅 [高さ](長さ・割合・auto。1 個なら高さは auto)
        std::optional<background_size> parse_background_size_words( std::span<const std::string_view> words )
        {
            if( words.size() == 1 && ( iequals( words[ 0 ], "cover" ) || iequals( words[ 0 ], "contain" ) ) )
            {
                return background_size{ .kind = iequals( words[ 0 ], "cover" ) ? background_size::mode::cover : background_size::mode::contain };
            }
            if( words.empty() || words.size() > 2 )
            {
                return std::nullopt;
            }
            const auto width = parse_length( words[ 0 ] );
            const auto height = words.size() == 2 ? parse_length( words[ 1 ] ) : std::optional<length>( length::automatic() );
            if( !width || !height || width->value < 0.0f || height->value < 0.0f )
            {
                return std::nullopt;
            }
            return background_size{ .width = *width, .height = *height };
        }

        std::optional<background_size> parse_background_size( std::string_view value )
        {
            return parse_background_size_words( split( value, ' ' ) );
        }

        // background-repeat: repeat / repeat-x / repeat-y / no-repeat、または横と縦(repeat・no-repeat)
        constexpr keyword<background_repeat> background_repeat_keywords[] = { { "repeat", { true, true } },
                                                                             { "repeat-x", { true, false } },
                                                                             { "repeat-y", { false, true } },
                                                                             { "no-repeat", { false, false } } };

        std::optional<background_repeat> parse_background_repeat_words( std::span<const std::string_view> words )
        {
            const auto first = words.empty() ? std::nullopt : parse_keyword( words[ 0 ], background_repeat_keywords );
            if( !first || words.size() == 1 )
            {
                return first;
            }
            const auto second = parse_keyword( words[ 1 ], background_repeat_keywords );
            if( words.size() != 2 || !second || first->x != first->y || second->x != second->y )   // repeat-x などは 1 個だけで書く
            {
                return std::nullopt;
            }
            return background_repeat{ first->x, second->y };
        }

        std::optional<background_repeat> parse_background_repeat( std::string_view value )
        {
            return parse_background_repeat_words( split( value, ' ' ) );
        }

        // background: none、色、グラデーション、または [url( パス )] [位置 [/ 大きさ]] [繰り返し] [色](順は問わない)。
        // 書かなかったものは既定に戻す(CSS と同じ)
        bool apply_background( style_patch& patch, std::string_view value, style_notes& notes )
        {
            if( split( value, ',' ).size() > 1 )
            {
                notes.push_back( unsupported( "背景の画像を重ねること(1 つだけ)" ) );
                return false;
            }
            style_patch out;
            out.background( color::transparent() ).gradient( std::nullopt ).background_image( {} );
            out.background_size( {} ).background_position( {} ).background_repeat( {} );
            const std::vector<std::string_view> words = split_words( value, '/' );
            std::vector<std::string_view> position;
            std::vector<std::string_view> repeats;
            bool image = false;
            bool fill = false;
            if( words.empty() )
            {
                return false;
            }
            for( std::size_t i = 0; i < words.size(); ++i )
            {
                const std::string_view word = words[ i ];
                if( word == "/" )
                {
                    // 位置 / 大きさ
                    std::size_t end = i + 1;
                    while( end < words.size() && end < i + 3 && parse_background_size_words( std::span( words ).subspan( i + 1, end - i ) ) )
                    {
                        ++end;
                    }
                    const auto size = parse_background_size_words( std::span( words ).subspan( i + 1, end - i - 1 ) );
                    if( position.empty() || !size )
                    {
                        return false;
                    }
                    out.background_size( *size );
                    i = end - 1;
                }
                else if( const auto c = parse_color( word ); c && !fill )
                {
                    out.background( *c );
                    fill = true;
                }
                else if( parse_keyword( word, background_repeat_keywords ) )
                {
                    repeats.push_back( word );
                }
                else if( position_keyword( word, false ) || position_keyword( word, true ) || parse_offset( word ) )
                {
                    position.push_back( word );
                }
                else if( !image && ( iequals( word, "none" ) || word.find( '(' ) != std::string_view::npos ) )
                {
                    style_patch layer;
                    if( !apply_background_image( layer, word, notes ) )
                    {
                        return false;
                    }
                    out.merge( layer );
                    image = true;
                }
                else
                {
                    constexpr std::string_view others[] = { "scroll", "fixed", "local", "border-box", "padding-box", "content-box" };
                    if( std::ranges::any_of( others, [ & ]( std::string_view o ) { return iequals( o, word ); } ) )
                    {
                        notes.push_back( unsupported( std::format( "background の {}(枠線の内側を基準に置き、枠線の下まで描く)", word ) ) );
                    }
                    return false;
                }
            }
            if( !position.empty() )
            {
                const auto p = parse_position( position, notes );
                if( !p )
                {
                    return false;
                }
                out.background_position( *p );
            }
            if( !repeats.empty() )
            {
                const auto r = parse_background_repeat_words( repeats );
                if( !r )
                {
                    return false;
                }
                out.background_repeat( *r );
            }
            patch.merge( out );
            return true;
        }

        // border-image-source: none / url( パス )
        std::optional<image_name> parse_border_image_source( std::string_view value )
        {
            if( iequals( trim( value ), "none" ) )
            {
                return image_name{};
            }
            const auto path = parse_url( value );
            return path ? std::optional<image_name>( image_name( *path ) ) : std::nullopt;
        }

        // 1〜4 個の値(上 右 下 左)を parse で読む
        template <class Parse>
        std::optional<offset_edges> parse_offset_edges( std::span<const std::string_view> words, Parse&& parse )
        {
            if( words.empty() || words.size() > 4 )
            {
                return std::nullopt;
            }
            std::array<offset_length, 4> v;
            for( std::size_t i = 0; i < words.size(); ++i )
            {
                const std::optional<offset_length> one = parse( words[ i ] );
                if( !one || one->pixels < 0.0f || one->ratio < 0.0f )
                {
                    return std::nullopt;
                }
                v[ i ] = *one;
            }
            const edge_indices at = edge_indices::of( words.size() );
            return offset_edges{ v[ at.left ], v[ at.top ], v[ at.right ], v[ at.bottom ] };
        }

        // border-image-slice: 画像のピクセルの数か割合 1〜4 個と fill(前か後ろ)
        bool apply_slice_words( style_patch& patch, std::vector<std::string_view> words )
        {
            const std::size_t count = words.size();
            std::erase_if( words, []( std::string_view w ) { return iequals( w, "fill" ); } );
            const auto slice = parse_offset_edges( words, []( std::string_view w ) -> std::optional<offset_length> {
                if( const auto pixels = parse_number( w ) )
                {
                    return offset_length( *pixels );
                }
                return trim( w ).ends_with( '%' ) ? parse_offset( w ) : std::nullopt;
            } );
            if( !slice || count > words.size() + 1 )
            {
                return false;
            }
            patch.border_image_slice( *slice ).border_image_fill( count > words.size() );
            return true;
        }

        bool apply_border_image_slice( style_patch& patch, std::string_view value, style_notes& )
        {
            return apply_slice_words( patch, split( value, ' ' ) );
        }

        // border-image-width: 長さか、border-width の何倍かの数(CSS と同じく、単位の無い数は px ではない)
        std::optional<offset_edges> parse_border_image_width_words( std::span<const std::string_view> words, style_notes& notes )
        {
            return parse_offset_edges( words, [ & ]( std::string_view w ) -> std::optional<offset_length> {
                if( const auto times = parse_number( w ) )
                {
                    return offset_length::percent( *times * 100.0f );
                }
                if( iequals( trim( w ), "auto" ) || trim( w ).ends_with( '%' ) )
                {
                    notes.push_back( unsupported( "border-image-width の auto と割合(長さか、border-width の何倍かの数で書く)" ) );
                    return std::nullopt;
                }
                return parse_offset( w );
            } );
        }

        bool apply_border_image_width( style_patch& patch, std::string_view value, style_notes& notes )
        {
            const auto width = parse_border_image_width_words( split( value, ' ' ), notes );
            if( !width )
            {
                return false;
            }
            patch.border_image_width( *width );
            return true;
        }

        // border-image-repeat: 横 [縦]
        constexpr keyword<slice_repeat> slice_repeat_keywords[] = { { "stretch", slice_repeat::stretch },
                                                                   { "repeat", slice_repeat::repeat },
                                                                   { "round", slice_repeat::round } };

        bool apply_slice_repeat_words( style_patch& patch, std::span<const std::string_view> words, style_notes& notes )
        {
            if( words.empty() || words.size() > 2 )
            {
                return false;
            }
            const auto x = parse_keyword( words[ 0 ], slice_repeat_keywords );
            const auto y = parse_keyword( words.back(), slice_repeat_keywords );
            if( !x || !y )
            {
                if( std::ranges::any_of( words, []( std::string_view w ) { return iequals( w, "space" ); } ) )
                {
                    notes.push_back( unsupported( "border-image-repeat: space(stretch・repeat・round だけ)" ) );
                }
                return false;
            }
            patch.border_image_repeat( { *x, *y } );
            return true;
        }

        bool apply_border_image_repeat( style_patch& patch, std::string_view value, style_notes& notes )
        {
            return apply_slice_repeat_words( patch, split( value, ' ' ), notes );
        }

        // border-image: none か、url( パス ) 切る位置 [/ 太さ] [埋め方](順は問わない)。書かなかったものは既定に戻す
        bool apply_border_image( style_patch& patch, std::string_view value, style_notes& notes )
        {
            std::vector<std::string_view> slice;
            std::vector<std::string_view> width;
            std::vector<std::string_view> repeats;
            image_name image;
            u32 slashes = 0;
            for( const std::string_view word : split_words( value, '/' ) )
            {
                if( word == "/" )
                {
                    ++slashes;
                }
                else if( const auto source = parse_border_image_source( word ) )
                {
                    image = *source;
                }
                else if( parse_keyword( word, slice_repeat_keywords ) || iequals( word, "space" ) )
                {
                    repeats.push_back( word );
                }
                else
                {
                    ( slashes == 0 ? slice : width ).push_back( word );
                }
            }
            if( slashes > 1 )
            {
                notes.push_back( unsupported( "border-image-outset(枠の外へは描かない)" ) );
                return false;
            }
            style_patch out;
            out.border_image_source( image ).border_image_slice( border_image_style::whole() ).border_image_fill( false );
            out.border_image_width( border_image_style::whole() ).border_image_repeat( {} );
            if( !slice.empty() && !apply_slice_words( out, slice ) )
            {
                return false;
            }
            if( slashes == 1 )
            {
                const auto w = parse_border_image_width_words( width, notes );
                if( !w || slice.empty() )
                {
                    return false;
                }
                out.border_image_width( *w );
            }
            if( !repeats.empty() && !apply_slice_repeat_words( out, repeats, notes ) )
            {
                return false;
            }
            patch.merge( out );
            return true;
        }

        using P = style_patch;
        using K = style_value_kind;
        constexpr property_parser parsers[] = {
            { "background", apply_background, "none", K::other },
            { "background-color", apply_background_color, "transparent", K::color },
            { "background-image", apply_background_image, "none", K::other },
            { "background-size", assign<parse_background_size, &P::background_size>, "auto", K::other },
            { "background-position", apply_position<&P::background_position>, "0 0", K::other },
            { "background-repeat", assign<parse_background_repeat, &P::background_repeat>, "repeat", K::keyword, keyword_names<background_repeat_keywords> },
            { "border-image", apply_border_image, "none", K::other },
            { "border-image-source", assign<parse_border_image_source, &P::border_image_source>, "none", K::other },
            { "border-image-slice", apply_border_image_slice, "100%", K::other },
            { "border-image-width", apply_border_image_width, "1", K::other },
            { "border-image-repeat", apply_border_image_repeat, "stretch", K::keyword, keyword_names<slice_repeat_keywords> },
        };
    }

    std::span<const property_parser> background_parsers() noexcept
    {
        return parsers;
    }
}
