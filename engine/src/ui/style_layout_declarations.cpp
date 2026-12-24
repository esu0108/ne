// 宣言を読む: 並べ方(display・flex・grid・大きさ・余白・位置・overflow)

#include "ui/style_declarations.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace ne::ui::detail
{
    namespace
    {
        constexpr keyword<align> align_keywords[] = { { "start", align::start },       { "flex-start", align::start }, { "self-start", align::start },
                                                     { "center", align::center },     { "end", align::end },          { "flex-end", align::end },
                                                     { "self-end", align::end },      { "stretch", align::stretch },  { "auto", align::automatic },
                                                     { "baseline", align::baseline } };

        constexpr keyword<justify> justify_keywords[] = { { "normal", justify::normal },
                                                         { "stretch", justify::stretch },
                                                         { "start", justify::start },
                                                         { "flex-start", justify::start },
                                                         { "center", justify::center },
                                                         { "end", justify::end },
                                                         { "flex-end", justify::end },
                                                         { "space-between", justify::space_between },
                                                         { "space-around", justify::space_around },
                                                         { "space-evenly", justify::space_evenly } };

        constexpr keyword<flex_wrap> wrap_keywords[] = { { "nowrap", flex_wrap::no_wrap }, { "wrap", flex_wrap::wrap }, { "wrap-reverse", flex_wrap::wrap_reverse } };

        constexpr keyword<align> items_keywords[] = { { "normal", align::stretch }, { "stretch", align::stretch }, { "start", align::start },
                                                     { "flex-start", align::start }, { "self-start", align::start }, { "center", align::center },
                                                     { "end", align::end },         { "flex-end", align::end },     { "self-end", align::end } };

        constexpr keyword<grid_flow> grid_flow_keywords[] = { { "row", grid_flow::row }, { "column", grid_flow::column } };

        // auto はスクロールバーを中身が溢れたときだけ描く CSS の auto。nss の scroll も溢れたときだけ描くので同じ
        constexpr keyword<overflow> overflow_keywords[] = { { "visible", overflow::visible }, { "hidden", overflow::hidden },
                                                           { "scroll", overflow::scroll },   { "auto", overflow::scroll } };

        constexpr keyword<bool> gutter_keywords[] = { { "auto", false }, { "stable", true } };

        constexpr keyword<display> display_keywords[] = { { "flex", display::flex }, { "none", display::none }, { "grid", display::grid } };

        constexpr keyword<position> position_keywords[] = { { "static", position::normal },
                                                           { "relative", position::relative },
                                                           { "absolute", position::absolute } };

        constexpr keyword<flex_direction> direction_keywords[] = { { "row", flex_direction::row },
                                                                  { "column", flex_direction::column },
                                                                  { "row-reverse", flex_direction::row_reverse },
                                                                  { "column-reverse", flex_direction::column_reverse } };

        constexpr std::string_view box_sizing_names[] = { "border-box" };

        std::optional<grid_template> parse_grid_template( std::string_view s ) { return parse_grid_tracks( s, true ); }

        std::optional<grid_template> parse_grid_auto_tracks( std::string_view s ) { return parse_grid_tracks( s, false ); }

        // max-width / max-height: none(上限なし。CSS)か長さ(nss では auto も上限なし)
        std::optional<length> parse_max_length( std::string_view s ) noexcept
        {
            return iequals( trim( s ), "none" ) ? std::optional<length>( length::automatic() ) : parse_length( s );
        }

        // overflow: 1〜2 個(横 縦)
        bool apply_overflow( style_patch& patch, std::string_view value, style_notes& )
        {
            const std::vector<std::string_view> words = split( value, ' ' );
            if( words.empty() || words.size() > 2 )
            {
                return false;
            }
            const auto x = parse_keyword( words.front(), overflow_keywords );
            const auto y = parse_keyword( words.back(), overflow_keywords );
            if( !x || !y )
            {
                return false;
            }
            patch.overflow( { *x, *y } );
            return true;
        }

        // gap・row-gap・column-gap の 1 つ(normal は 0)
        std::optional<float> parse_gap( std::string_view s ) noexcept
        {
            return iequals( trim( s ), "normal" ) ? std::optional<float>( 0.0f ) : parse_pixels( s );
        }

        // margin: 1〜4 個(auto も書ける)
        bool apply_margin( style_patch& patch, std::string_view value, style_notes& )
        {
            if( const auto v = parse_edges_with_auto( value, true ) )
            {
                patch.margin( v->values ).margin_auto( v->automatic );
                return true;
            }
            return false;
        }

        // margin-left など(auto なら値は 0 でマークを付ける)
        template <auto side, auto automatic>
        bool apply_margin_side( style_patch& patch, std::string_view value, style_notes& )
        {
            if( iequals( trim( value ), "auto" ) )
            {
                ( patch.*side )( 0.0f );
                ( patch.*automatic )( true );
                return true;
            }
            if( const auto v = parse_pixels( value ) )
            {
                ( patch.*side )( *v );
                ( patch.*automatic )( false );
                return true;
            }
            return false;
        }

        // inset: 1〜4 個(上 右 下 左。長さ・割合・auto)
        bool apply_inset( style_patch& patch, std::string_view value, style_notes& )
        {
            const std::vector<std::string_view> parts = split( value, ' ' );
            if( parts.empty() || parts.size() > 4 )
            {
                return false;
            }
            std::array<offset_length, 4> v;
            std::array<bool, 4> specified{};
            for( std::size_t i = 0; i < parts.size(); ++i )
            {
                if( iequals( trim( parts[ i ] ), "auto" ) )
                {
                    continue;
                }
                const auto p = parse_offset( parts[ i ] );
                if( !p )
                {
                    return false;
                }
                v[ i ] = *p;
                specified[ i ] = true;
            }
            const edge_indices at = edge_indices::of( parts.size() );
            patch.inset( { v[ at.left ], v[ at.top ], v[ at.right ], v[ at.bottom ] } )
                .inset_specified( edge_flags{ specified[ at.left ], specified[ at.top ], specified[ at.right ], specified[ at.bottom ] } );
            return true;
        }

        // aspect-ratio: auto か 幅 [/ 高さ]。0 を含む比は auto と同じ(CSS の degenerate ratio)
        bool apply_aspect_ratio( style_patch& patch, std::string_view value, style_notes& notes )
        {
            if( iequals( trim( value ), "auto" ) )
            {
                patch.aspect_ratio( 0.0f );
                return true;
            }
            for( const std::string_view word : split( value, ' ' ) )
            {
                if( iequals( word, "auto" ) )
                {
                    notes.push_back( unsupported( "aspect-ratio の auto と比の両方(どちらかだけを書く。画像は auto なら元の比を保つ)" ) );
                    return false;
                }
            }
            const std::vector<std::string_view> parts = split( value, '/' );
            if( parts.empty() || parts.size() > 2 )
            {
                return false;
            }
            const auto width = parse_number( parts[ 0 ] );
            const auto height = parts.size() == 2 ? parse_number( parts[ 1 ] ) : std::optional<float>( 1.0f );
            if( !width || !height || *width < 0.0f || *height < 0.0f )
            {
                return false;
            }
            patch.aspect_ratio( *height > 0.0f ? *width / *height : 0.0f );
            return true;
        }

        // left / top / right / bottom(auto ならその辺を書かなかったことにする)
        template <auto side, auto specified>
        bool apply_inset_side( style_patch& patch, std::string_view value, style_notes& )
        {
            if( iequals( trim( value ), "auto" ) )
            {
                ( patch.*side )( 0.0f );
                ( patch.*specified )( false );
                return true;
            }
            if( const auto v = parse_offset( value ) )
            {
                ( patch.*side )( *v );
                ( patch.*specified )( true );
                return true;
            }
            return false;
        }

        // gap: 1〜2 個(行の間 列の間)
        bool apply_gap( style_patch& patch, std::string_view value, style_notes& )
        {
            const std::vector<std::string_view> parts = split( value, ' ' );
            if( parts.empty() || parts.size() > 2 )
            {
                return false;
            }
            const auto row = parse_gap( parts[ 0 ] );
            const auto column = parse_gap( parts.size() == 2 ? parts[ 1 ] : parts[ 0 ] );
            if( !row || !column )
            {
                return false;
            }
            patch.gap( glm::vec2( *column, *row ) );   // gap の x は列の間、y は行の間
            return true;
        }

        // flex: none / auto / 伸び [縮み] [基準] / 基準(CSS の省略形。数 1 つなら基準は 0)
        bool apply_flex( style_patch& patch, std::string_view value, style_notes& )
        {
            const std::string_view v = trim( value );
            if( iequals( v, "none" ) )
            {
                patch.flex_grow( 0.0f ).flex_shrink( 0.0f ).flex_basis( length::automatic() );
                return true;
            }
            if( iequals( v, "auto" ) )
            {
                patch.flex_grow( 1.0f ).flex_shrink( 1.0f ).flex_basis( length::automatic() );
                return true;
            }
            const std::vector<std::string_view> parts = split( v, ' ' );
            if( parts.empty() || parts.size() > 3 )
            {
                return false;
            }
            std::vector<float> numbers;
            std::optional<length> basis;
            bool basis_between = false;   // 伸びと縮みの間に基準(CSS では書けない)
            for( const std::string_view part : parts )
            {
                // 単位の無い数は伸び・縮み(続けて書く。3 つ目の 0 は基準)。ほかは基準
                if( const auto n = parse_number( part ) )
                {
                    if( numbers.size() == 2 && *n == 0.0f && !basis )
                    {
                        basis = length::px( 0.0f );
                        continue;
                    }
                    if( numbers.size() == 2 || basis_between || *n < 0.0f )
                    {
                        return false;
                    }
                    numbers.push_back( *n );
                }
                else if( const auto l = parse_length( part ); l && !basis )
                {
                    basis = l;
                    basis_between = numbers.size() == 1;
                }
                else
                {
                    return false;
                }
            }
            patch.flex_grow( numbers.empty() ? 1.0f : numbers[ 0 ] )
                .flex_shrink( numbers.size() >= 2 ? numbers[ 1 ] : 1.0f )
                .flex_basis( basis ? *basis : length::px( 0.0f ) );
            return true;
        }

        // flex-flow: 向き と 折り返し(どちらも省略可。順は問わない)
        bool apply_flex_flow( style_patch& patch, std::string_view value, style_notes& )
        {
            std::optional<flex_direction> direction;
            std::optional<flex_wrap> wrap;
            const std::vector<std::string_view> parts = split( value, ' ' );
            if( parts.empty() || parts.size() > 2 )
            {
                return false;
            }
            for( const std::string_view part : parts )
            {
                if( const auto d = parse_keyword( part, direction_keywords ); d && !direction )
                {
                    direction = d;
                }
                else if( const auto w = parse_keyword( part, wrap_keywords ); w && !wrap )
                {
                    wrap = w;
                }
                else
                {
                    return false;
                }
            }
            patch.direction( direction.value_or( flex_direction::row ) ).wrap( wrap.value_or( flex_wrap::no_wrap ) );
            return true;
        }

        // place-items / place-content / place-self: 縦(align) [横(justify)](1 個なら両方に同じ値)
        template <const auto& align_table, auto align_setter, const auto& justify_table, auto justify_setter>
        bool apply_place( style_patch& patch, std::string_view value, style_notes& )
        {
            const std::vector<std::string_view> parts = split( value, ' ' );
            if( parts.empty() || parts.size() > 2 )
            {
                return false;
            }
            const auto a = parse_keyword( parts[ 0 ], align_table );
            const auto j = parse_keyword( parts.back(), justify_table );
            if( !a || !j )
            {
                return false;
            }
            ( patch.*align_setter )( *a );
            ( patch.*justify_setter )( *j );
            return true;
        }

        // box-sizing: border-box だけ(nss の大きさはいつも枠線と余白を含む)。content-box は対応していない
        bool apply_box_sizing( style_patch&, std::string_view value, style_notes& notes )
        {
            if( iequals( trim( value ), "border-box" ) )
            {
                return true;   // 既定と同じ
            }
            if( iequals( trim( value ), "content-box" ) )
            {
                notes.push_back( unsupported( "box-sizing: content-box(大きさはいつも枠線と余白を含む border-box)" ) );
            }
            return false;
        }

        using P = style_patch;
        using K = style_value_kind;
        constexpr property_parser parsers[] = {
            { "display", assign_keyword<display_keywords, &P::display>, "flex", K::keyword, keyword_names<display_keywords> },
            { "position", assign_keyword<position_keywords, &P::position>, "static", K::keyword, keyword_names<position_keywords> },
            { "flex-direction", assign_keyword<direction_keywords, &P::direction>, "row", K::keyword, keyword_names<direction_keywords> },
            { "flex-wrap", assign_keyword<wrap_keywords, &P::wrap>, "nowrap", K::keyword, keyword_names<wrap_keywords> },
            { "flex-flow", apply_flex_flow, "row nowrap", K::other },
            { "justify-content", assign_keyword<justify_keywords, &P::justify_content>, "normal", K::keyword, keyword_names<justify_keywords> },
            { "align-items", assign_keyword<align_keywords, &P::align_items>, "stretch", K::keyword, keyword_names<align_keywords> },
            { "align-self", assign_keyword<align_keywords, &P::align_self>, "auto", K::keyword, keyword_names<align_keywords> },
            { "align-content", assign_keyword<justify_keywords, &P::align_content>, "normal", K::keyword, keyword_names<justify_keywords> },
            { "justify-items", assign_keyword<items_keywords, &P::justify_items>, "normal", K::keyword, keyword_names<items_keywords> },
            { "justify-self", assign_keyword<align_keywords, &P::justify_self>, "auto", K::keyword, keyword_names<align_keywords> },
            { "place-items", apply_place<align_keywords, &P::align_items, items_keywords, &P::justify_items>, "stretch", K::other },
            { "place-content", apply_place<justify_keywords, &P::align_content, justify_keywords, &P::justify_content>, "normal", K::other },
            { "place-self", apply_place<align_keywords, &P::align_self, align_keywords, &P::justify_self>, "auto", K::other },
            { "grid-template-columns", assign<parse_grid_template, &P::grid_template_columns>, "none", K::other },
            { "grid-template-rows", assign<parse_grid_template, &P::grid_template_rows>, "none", K::other },
            { "grid-auto-columns", assign<parse_grid_auto_tracks, &P::grid_auto_columns>, "auto", K::other },
            { "grid-auto-rows", assign<parse_grid_auto_tracks, &P::grid_auto_rows>, "auto", K::other },
            { "grid-auto-flow", assign_keyword<grid_flow_keywords, &P::grid_auto_flow>, "row", K::keyword, keyword_names<grid_flow_keywords> },
            { "grid-column", assign<parse_grid_placement, &P::grid_column>, "auto", K::other },
            { "grid-row", assign<parse_grid_placement, &P::grid_row>, "auto", K::other },
            { "overflow", apply_overflow, "visible", K::keyword, keyword_names<overflow_keywords> },
            { "overflow-x", assign_keyword<overflow_keywords, &P::overflow_x>, "visible", K::keyword, keyword_names<overflow_keywords> },
            { "overflow-y", assign_keyword<overflow_keywords, &P::overflow_y>, "visible", K::keyword, keyword_names<overflow_keywords> },
            { "scrollbar-gutter", assign_keyword<gutter_keywords, &P::scrollbar_gutter>, "auto", K::keyword, keyword_names<gutter_keywords> },
            { "flex", apply_flex, "0 1 auto", K::other },
            { "flex-grow", assign<parse_number, &P::flex_grow>, "0", K::number },
            { "flex-shrink", assign<parse_number, &P::flex_shrink>, "1", K::number },
            { "flex-basis", assign<parse_length, &P::flex_basis>, "auto", K::length },
            { "width", assign<parse_size, &P::width>, "auto", K::length },
            { "height", assign<parse_size, &P::height>, "auto", K::length },
            { "min-width", assign<parse_length, &P::min_width>, "auto", K::length },
            { "min-height", assign<parse_length, &P::min_height>, "auto", K::length },
            { "max-width", assign<parse_max_length, &P::max_width>, "none", K::length },
            { "max-height", assign<parse_max_length, &P::max_height>, "none", K::length },
            { "aspect-ratio", apply_aspect_ratio, "auto", K::other },
            { "box-sizing", apply_box_sizing, "border-box", K::keyword, box_sizing_names },
            { "padding", assign<parse_edges, &P::padding>, "0", K::length },
            { "padding-left", assign<parse_pixels, &P::padding_left>, "0", K::length },
            { "padding-top", assign<parse_pixels, &P::padding_top>, "0", K::length },
            { "padding-right", assign<parse_pixels, &P::padding_right>, "0", K::length },
            { "padding-bottom", assign<parse_pixels, &P::padding_bottom>, "0", K::length },
            { "margin", apply_margin, "0", K::length },
            { "margin-left", apply_margin_side<&P::margin_left, &P::margin_left_auto>, "0", K::length },
            { "margin-top", apply_margin_side<&P::margin_top, &P::margin_top_auto>, "0", K::length },
            { "margin-right", apply_margin_side<&P::margin_right, &P::margin_right_auto>, "0", K::length },
            { "margin-bottom", apply_margin_side<&P::margin_bottom, &P::margin_bottom_auto>, "0", K::length },
            { "inset", apply_inset, "auto", K::length },
            { "left", apply_inset_side<&P::left, &P::left_specified>, "auto", K::length },
            { "right", apply_inset_side<&P::right, &P::right_specified>, "auto", K::length },
            { "top", apply_inset_side<&P::top, &P::top_specified>, "auto", K::length },
            { "bottom", apply_inset_side<&P::bottom, &P::bottom_specified>, "auto", K::length },
            { "gap", apply_gap, "0", K::length },
            { "row-gap", assign<parse_gap, &P::row_gap>, "0", K::length },
            { "column-gap", assign<parse_gap, &P::column_gap>, "0", K::length },
            { "grid-gap", apply_gap, "0", K::length },                             // gap の古い名前(CSS でも読める)
            { "grid-row-gap", assign<parse_gap, &P::row_gap>, "0", K::length },
            { "grid-column-gap", assign<parse_gap, &P::column_gap>, "0", K::length },
        };
    }

    std::span<const property_parser> layout_parsers() noexcept
    {
        return parsers;
    }
}
