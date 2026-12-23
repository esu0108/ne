// 宣言を読む: 文字(フォント・揃え・折り返し・縁取り・下線など)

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
        constexpr keyword<text_align> text_align_keywords[] = { { "start", text_align::start }, { "left", text_align::start },
                                                               { "center", text_align::center }, { "end", text_align::end },
                                                               { "right", text_align::end } };

        constexpr keyword<bool> text_overflow_keywords[] = { { "clip", false }, { "ellipsis", true } };

        // white-space は折り返しと、空白と改行の扱いの 2 つを決める
        struct white_space_value
        {
            bool wrap;
            white_space_collapse collapse;
        };

        constexpr keyword<white_space_value> white_space_keywords[] = { { "normal", { true, white_space_collapse::collapse } },
                                                                        { "nowrap", { false, white_space_collapse::collapse } },
                                                                        { "pre", { false, white_space_collapse::preserve } },
                                                                        { "pre-wrap", { true, white_space_collapse::preserve } },
                                                                        { "pre-line", { true, white_space_collapse::preserve_breaks } } };

        constexpr keyword<bool> font_style_keywords[] = { { "normal", false }, { "italic", true }, { "oblique", true } };

        // letter-spacing: normal(0)か長さ
        std::optional<float> parse_letter_spacing( std::string_view s ) noexcept
        {
            return iequals( trim( s ), "normal" ) ? std::optional( 0.0f ) : parse_pixels( s );
        }

        // line-clamp: none(0)か 1 以上の整数
        std::optional<u32> parse_line_clamp( std::string_view s ) noexcept
        {
            if( iequals( trim( s ), "none" ) )
            {
                return 0u;
            }
            const auto v = parse_number( s );
            return v && *v == std::floor( *v ) && *v >= 1.0f && *v <= 1.0e6f ? std::optional( static_cast<u32>( *v ) ) : std::nullopt;
        }

        bool apply_white_space( style_patch& patch, std::string_view value, style_notes& )
        {
            const std::optional<white_space_value> v = parse_keyword( value, white_space_keywords );
            if( v )
            {
                patch.text_wrap( v->wrap ).white_space_collapse( v->collapse );
            }
            return v.has_value();
        }

        // line-height: 倍率・normal(nss の既定の倍率)・割合・em(倍率と同じ)・長さ(字の大きさ font_size で割った倍率。
        // font_size が無ければ自分の字の大きさ。CSS と違い、子は長さでなく倍率を受け継ぐ)
        std::optional<float> parse_line_height_for( std::string_view s, std::optional<float> font_size ) noexcept
        {
            s = trim( s );
            if( iequals( s, "normal" ) )
            {
                return text_content{}.line_height;
            }
            if( const auto n = parse_number( s ) )
            {
                return n;
            }
            if( s.ends_with( '%' ) )
            {
                const auto v = parse_number( s.substr( 0, s.size() - 1 ) );
                return v ? std::optional<float>( *v / 100.0f ) : std::nullopt;
            }
            if( iends_with( s, "em" ) && !iends_with( s, "rem" ) )
            {
                return parse_number( s.substr( 0, s.size() - 2 ) );
            }
            const auto px = parse_pixels( s );
            const float size = font_size ? *font_size : current_length_bases().em;
            return px && size > 0.0f ? std::optional<float>( *px / size ) : std::nullopt;
        }

        std::optional<float> parse_line_height( std::string_view s ) noexcept
        {
            return parse_line_height_for( s, std::nullopt );
        }

        // font-size: 長さ・em・rem・割合(em と割合は親の字の大きさが基準)
        std::optional<float> parse_font_size( std::string_view s ) noexcept
        {
            s = trim( s );
            if( s.ends_with( '%' ) )
            {
                const auto v = parse_number( s.substr( 0, s.size() - 1 ) );
                return v ? std::optional<float>( *v / 100.0f * current_length_bases().em ) : std::nullopt;
            }
            return parse_pixels( s );
        }

        // font-weight の値: 1〜1000 / normal(400)/ bold(700)
        std::optional<float> parse_font_weight( std::string_view value ) noexcept
        {
            const std::string_view v = trim( value );
            const std::optional<float> weight = iequals( v, "normal" ) ? 400.0f : iequals( v, "bold" ) ? 700.0f : parse_number( v );
            return weight && *weight >= 1.0f && *weight <= 1000.0f ? weight : std::nullopt;
        }

        // font-family の値: font_library の系統の名前("" で囲んでもよい)。CSS の候補の並びは最初の 1 つを使う(候補は系統が持つ)
        std::optional<std::string> parse_font_family( std::string_view value, style_notes& notes )
        {
            const std::vector<std::string_view> names = split( value, ',' );
            if( names.empty() )
            {
                return std::nullopt;
            }
            std::string_view v = trim( names[ 0 ] );
            if( v.size() >= 2 && ( v.front() == '"' || v.front() == '\'' ) && v.back() == v.front() )
            {
                v = v.substr( 1, v.size() - 2 );
            }
            if( v.empty() || v.find( ';' ) != std::string_view::npos )
            {
                return std::nullopt;
            }
            if( names.size() > 1 )
            {
                notes.push_back( unsupported( std::format( "font-family の候補の並び(最初の {} だけを使う。候補は font_library の系統が持つ)", v ) ) );
            }
            return std::string( v );
        }

        bool apply_font_weight( style_patch& patch, std::string_view value, style_notes& )
        {
            if( const auto weight = parse_font_weight( value ) )
            {
                patch.font_weight( *weight );
                return true;
            }
            return false;
        }

        bool apply_font_family( style_patch& patch, std::string_view value, style_notes& notes )
        {
            if( auto family = parse_font_family( value, notes ) )
            {
                patch.font_family( std::move( *family ) );
                return true;
            }
            return false;
        }

        // font: [斜体] [太さ] 大きさ[/行の高さ] 系統(CSS の省略形のうち nss が持つ項目。斜体と太さは順を問わない。small-caps・幅は対応していない)。
        // 省いた斜体・太さ・行の高さは既定の値に戻す(CSS と同じ。太さの既定はフォントの太さ)
        bool apply_font( style_patch& patch, std::string_view value, style_notes& notes )
        {
            value = trim( value );
            constexpr std::string_view system_fonts[] = { "caption", "icon", "menu", "message-box", "small-caption", "status-bar" };
            if( std::ranges::any_of( system_fonts, [ & ]( std::string_view f ) { return iequals( value, f ); } ) )
            {
                notes.push_back( unsupported( std::format( "font: {}(システムのフォント)", value ) ) );
                return false;
            }
            constexpr std::string_view size_keywords[] = { "xx-small", "x-small", "small", "medium", "large", "x-large", "xx-large", "xxx-large",
                                                           "larger", "smaller" };
            std::size_t at = 0;
            const auto skip_spaces = [ & ] {
                while( at < value.size() && ( value[ at ] == ' ' || value[ at ] == '\t' ) )
                {
                    ++at;
                }
            };
            const auto read_word = [ & ] {
                skip_spaces();
                const std::size_t begin = at;
                while( at < value.size() && value[ at ] != ' ' && value[ at ] != '\t' && value[ at ] != '/' )
                {
                    ++at;
                }
                return value.substr( begin, at - begin );
            };
            std::optional<float> weight;
            std::optional<bool> italic;
            std::optional<float> size;
            while( !size )
            {
                const std::string_view word = read_word();
                if( word.empty() )
                {
                    return false;
                }
                if( const auto px = parse_font_size( word ); px && !parse_number( word ) && *px >= 0.0f )
                {
                    size = px;   // 単位の付いた長さ(単位の無い数は太さ)
                }
                else if( iequals( word, "normal" ) )
                {
                    continue;
                }
                else if( const auto w = parse_font_weight( word ); w && !weight )
                {
                    weight = w;
                }
                else if( const auto slope = parse_keyword( word, font_style_keywords ); slope && !italic )
                {
                    italic = slope;
                }
                else if( iequals( word, "small-caps" ) || iends_with( word, "condensed" ) ||
                         iends_with( word, "expanded" ) )
                {
                    notes.push_back( unsupported( std::format( "font の {}(small-caps・幅は無い)", word ) ) );
                }
                else if( std::ranges::any_of( size_keywords, [ & ]( std::string_view k ) { return iequals( word, k ); } ) )
                {
                    notes.push_back( unsupported( std::format( "字の大きさの言葉 {}(px・em・rem・% で書く)", word ) ) );
                    return false;
                }
                else
                {
                    notes.clear();
                    return false;
                }
            }
            std::optional<float> leading = text_content{}.line_height;
            skip_spaces();
            if( at < value.size() && value[ at ] == '/' )
            {
                ++at;
                const std::string_view word = read_word();
                if( const auto lh = parse_line_height_for( word, *size ) )
                {
                    leading = lh;
                }
                else
                {
                    notes.clear();
                    return false;
                }
            }
            auto family = parse_font_family( value.substr( at ), notes );
            if( !family )
            {
                return false;
            }
            patch.font_size( *size ).font_style( italic.value_or( false ) ).font_weight( weight.value_or( text_content{}.weight ) ).line_height( *leading ).font_family( std::move( *family ) );
            return true;
        }

        // text-outline / text-glow: none か 太さ(半径)色
        template <auto width_setter, auto color_setter>
        bool apply_text_effect( style_patch& patch, std::string_view value, style_notes& )
        {
            if( iequals( trim( value ), "none" ) )
            {
                ( patch.*width_setter )( 0.0f );
                ( patch.*color_setter )( color::transparent() );
                return true;
            }
            const std::vector<std::string_view> parts = split( value, ' ' );
            if( parts.size() != 2 )
            {
                return false;
            }
            const auto width = parse_pixels( parts[ 0 ] );
            const auto c = parse_color( parts[ 1 ] );
            if( !width || !c || *width < 0.0f )
            {
                return false;
            }
            ( patch.*width_setter )( *width );
            ( patch.*color_setter )( *c );
            return true;
        }

        // text-decoration: none / underline / line-through(両方は空白で並べる)
        bool apply_text_decoration( style_patch& patch, std::string_view value, style_notes& )
        {
            bool underline = false;
            bool strikeout = false;
            const std::vector<std::string_view> parts = split( value, ' ' );
            for( const std::string_view part : parts )
            {
                const std::string_view word = trim( part );
                if( iequals( word, "underline" ) )
                {
                    underline = true;
                }
                else if( iequals( word, "line-through" ) )
                {
                    strikeout = true;
                }
                else if( !iequals( word, "none" ) || parts.size() != 1 )
                {
                    return false;
                }
            }
            patch.text_underline( underline ).text_strikeout( strikeout );
            return true;
        }

        using P = style_patch;
        using K = style_value_kind;
        constexpr property_parser parsers[] = {
            { "font", apply_font, "16px initial", K::other },
            { "font-size", assign<parse_font_size, &P::font_size>, "16px", K::length },
            { "font-weight", apply_font_weight, "normal", K::number },
            { "font-family", apply_font_family, "initial", K::other },
            { "font-style", assign_keyword<font_style_keywords, &P::font_style>, "normal", K::keyword, keyword_names<font_style_keywords> },
            { "letter-spacing", assign<parse_letter_spacing, &P::letter_spacing>, "normal", K::length },
            { "line-clamp", assign<parse_line_clamp, &P::line_clamp>, "none", K::number },
            { "line-height", assign<parse_line_height, &P::line_height>, "normal", K::number },
            { "text-align", assign_keyword<text_align_keywords, &P::text_align>, "start", K::keyword, keyword_names<text_align_keywords> },
            { "white-space", apply_white_space, "normal", K::keyword, keyword_names<white_space_keywords> },
            { "text-outline", apply_text_effect<&P::text_outline_width, &P::text_outline>, "none", K::other },
            { "text-glow", apply_text_effect<&P::text_glow_radius, &P::text_glow>, "none", K::other },
            { "text-decoration", apply_text_decoration, "none", K::other },
            { "text-overflow", assign_keyword<text_overflow_keywords, &P::text_overflow>, "clip", K::keyword, keyword_names<text_overflow_keywords> },
            { "text-decoration-color", assign<parse_color, &P::text_decoration_color>, "transparent", K::color },
        };
    }

    std::span<const property_parser> text_parsers() noexcept
    {
        return parsers;
    }
}
