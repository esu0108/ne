// スタイルの宣言(項目: 値)を読む。項目ごとに「値を読んで patch に書く」関数を表に並べる。
// 読めない値は、CSS では書けるが nss では対応していない物(単位 em、display: block など)なら理由を付けて知らせ、
// 書き間違いと分ける(diagnose_value)。initial / inherit / unset はすべての項目で読む(apply_wide_keyword)

#include "ui/style_parsing.h"

#include <algorithm>
#include <array>
#include <format>
#include <limits>

namespace ne::ui
{
    namespace detail
    {
        namespace
        {
            // 読めたが一部が使えない・読めなかった理由の知らせ(項目の名前は apply_declaration が前に付ける)
            using style_notes = std::vector<std::string>;

            std::string unsupported( std::string_view what )
            {
                return std::string( unsupported_prefix ) + std::string( what );
            }

            constexpr keyword<align> align_keywords[] = { { "start", align::start },       { "flex-start", align::start }, { "self-start", align::start },
                                                         { "center", align::center },     { "end", align::end },          { "flex-end", align::end },
                                                         { "self-end", align::end },      { "stretch", align::stretch },  { "auto", align::automatic } };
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
            constexpr keyword<style_property> transition_keywords[] = {
                { "all", style_property::count },
                { "background", style_property::background },
                { "background-color", style_property::background },
                { "color", style_property::text_color },
                { "opacity", style_property::opacity },
                { "border-radius", style_property::radius },
                { "border-top-width", style_property::border_top_width },
                { "border-right-width", style_property::border_right_width },
                { "border-bottom-width", style_property::border_bottom_width },
                { "border-left-width", style_property::border_left_width },
                { "border-top-color", style_property::border_top_color },
                { "border-right-color", style_property::border_right_color },
                { "border-bottom-color", style_property::border_bottom_color },
                { "border-left-color", style_property::border_left_color },
                { "box-shadow", style_property::shadow },
                { "transform", style_property::transform },
                { "translate", style_property::translate },
                { "scale", style_property::scale },
                { "rotate", style_property::rotate },
            };

            constexpr keyword<flex_wrap> wrap_keywords[] = { { "nowrap", flex_wrap::no_wrap }, { "wrap", flex_wrap::wrap }, { "wrap-reverse", flex_wrap::wrap_reverse } };
            constexpr keyword<align> items_keywords[] = { { "normal", align::stretch }, { "stretch", align::stretch }, { "start", align::start },
                                                         { "flex-start", align::start }, { "self-start", align::start }, { "center", align::center },
                                                         { "end", align::end },         { "flex-end", align::end },     { "self-end", align::end } };
            constexpr keyword<grid_flow> grid_flow_keywords[] = { { "row", grid_flow::row }, { "column", grid_flow::column } };
            // auto はスクロールバーを中身が溢れたときだけ描く CSS の auto。nss の scroll も溢れたときだけ描くので同じ
            constexpr keyword<overflow> overflow_keywords[] = { { "visible", overflow::visible }, { "hidden", overflow::hidden },
                                                               { "scroll", overflow::scroll },   { "auto", overflow::scroll } };
            constexpr keyword<bool> gutter_keywords[] = { { "auto", false }, { "stable", true } };
            constexpr keyword<bool> pointer_events_keywords[] = { { "auto", true }, { "none", false } };
            constexpr keyword<text_align> text_align_keywords[] = { { "start", text_align::start }, { "left", text_align::start },
                                                                   { "center", text_align::center }, { "end", text_align::end },
                                                                   { "right", text_align::end } };
            constexpr keyword<bool> white_space_keywords[] = { { "normal", true }, { "nowrap", false } };
            // collapse は表の行・列のほかでは hidden と同じ(CSS)
            constexpr keyword<bool> visibility_keywords[] = { { "visible", true }, { "hidden", false }, { "collapse", false } };
            constexpr keyword<display> display_keywords[] = { { "flex", display::flex }, { "none", display::none }, { "grid", display::grid } };
            constexpr keyword<position> position_keywords[] = { { "static", position::normal },
                                                               { "relative", position::relative },
                                                               { "absolute", position::absolute } };
            constexpr keyword<flex_direction> direction_keywords[] = { { "row", flex_direction::row },
                                                                      { "column", flex_direction::column },
                                                                      { "row-reverse", flex_direction::row_reverse },
                                                                      { "column-reverse", flex_direction::column_reverse } };
            constexpr std::string_view box_sizing_names[] = { "border-box" };
            constexpr std::string_view border_style_names[] = { "none", "hidden", "solid" };

            // 項目の値を読んで patch に書く関数。読めなければ false を返し、patch は変えない。
            // 読めたが一部を使わない・読めなかった理由は notes に足す
            using apply_fn = bool ( * )( style_patch&, std::string_view, style_notes& );

            // 読む関数 parse の結果を setter で書く
            template <auto parse, auto setter>
            bool assign( style_patch& patch, std::string_view value, style_notes& )
            {
                if( const auto v = parse( value ) )
                {
                    ( patch.*setter )( *v );
                    return true;
                }
                return false;
            }

            // キーワードの表 table で読んで setter で書く
            template <const auto& table, auto setter>
            bool assign_keyword( style_patch& patch, std::string_view value, style_notes& )
            {
                if( const auto v = parse_keyword( value, table ) )
                {
                    ( patch.*setter )( *v );
                    return true;
                }
                return false;
            }

            std::optional<grid_template> parse_grid_template( std::string_view s ) { return parse_grid_tracks( s, true ); }
            std::optional<grid_template> parse_grid_auto_tracks( std::string_view s ) { return parse_grid_tracks( s, false ); }

            // max-width / max-height: none(上限なし。CSS)か長さ(nss では auto も上限なし)
            std::optional<length> parse_max_length( std::string_view s ) noexcept
            {
                return iequals( trim( s ), "none" ) ? std::optional<length>( length::automatic() ) : parse_length( s );
            }

            // 0〜1 の数か割合(opacity)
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
                const float size = font_size ? *font_size : current_font_lengths().em;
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
                    return v ? std::optional<float>( *v / 100.0f * current_font_lengths().em ) : std::nullopt;
                }
                return parse_pixels( s );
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

            // inset: 1〜4 個(上 右 下 左。auto も書ける)
            bool apply_inset( style_patch& patch, std::string_view value, style_notes& )
            {
                if( const auto v = parse_edges_with_auto( value, true ) )
                {
                    const edge_flags& a = v->automatic;
                    patch.inset( v->values ).inset_specified( edge_flags{ !a.left, !a.top, !a.right, !a.bottom } );
                    return true;
                }
                return false;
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
                if( const auto v = parse_pixels( value ) )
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

            bool apply_background_color( style_patch& patch, std::string_view value, style_notes& )
            {
                if( const auto c = parse_color( value ) )
                {
                    patch.background( *c ).gradient( std::nullopt );
                    return true;
                }
                return false;
            }

            // linear-gradient の向き: 角度(deg / turn / rad / grad)か to 辺 [辺](角の向きは正方形のときの角度。CSS は箱の縦横比で変わる)
            std::optional<float> parse_gradient_direction( std::string_view s )
            {
                s = trim( s );
                if( !istarts_with( s, "to " ) )
                {
                    return parse_angle( s );
                }
                bool top = false, bottom = false, left = false, right = false;
                const std::vector<std::string_view> sides = split( s.substr( 3 ), ' ' );
                if( sides.empty() || sides.size() > 2 )
                {
                    return std::nullopt;
                }
                for( const std::string_view side : sides )
                {
                    bool& flag = iequals( side, "top" ) ? top : iequals( side, "bottom" ) ? bottom : iequals( side, "left" ) ? left : right;
                    if( flag || !( iequals( side, "top" ) || iequals( side, "bottom" ) || iequals( side, "left" ) || iequals( side, "right" ) ) )
                    {
                        return std::nullopt;
                    }
                    flag = true;
                }
                if( ( top && bottom ) || ( left && right ) )
                {
                    return std::nullopt;
                }
                const float x = right ? 1.0f : left ? -1.0f : 0.0f;
                const float y = top ? 1.0f : bottom ? -1.0f : 0.0f;
                // 0 = 上へ、90 = 右へ(時計回り)
                const float degrees = glm::degrees( std::atan2( x, y ) );
                return degrees < 0.0f ? degrees + 360.0f : degrees;
            }

            // background: none、色、linear-gradient( [向き,] 色, 色 )(向きを省くと上から下)
            bool apply_background( style_patch& patch, std::string_view value, style_notes& notes )
            {
                if( iequals( trim( value ), "none" ) )
                {
                    patch.background( color::transparent() ).gradient( std::nullopt );
                    return true;
                }
                const auto args = function_arguments( value, "linear-gradient" );
                if( !args )
                {
                    return apply_background_color( patch, value, notes );
                }
                if( args->size() < 2 )
                {
                    return false;
                }
                const std::optional<float> given = parse_color( ( *args )[ 0 ] ) ? std::nullopt : parse_gradient_direction( ( *args )[ 0 ] );
                const std::size_t first_color = given ? 1 : 0;
                if( !given && !parse_color( ( *args )[ 0 ] ) )
                {
                    return false;
                }
                const std::size_t colors = args->size() - first_color;
                std::vector<color> stops;
                for( std::size_t i = first_color; i < args->size(); ++i )
                {
                    const auto c = parse_color( ( *args )[ i ] );
                    if( !c )
                    {
                        if( split( ( *args )[ i ], ' ' ).size() > 1 )
                        {
                            notes.push_back( unsupported( "グラデーションの色の位置(2 色を端から端へ描く)" ) );
                        }
                        return false;
                    }
                    stops.push_back( *c );
                }
                if( colors != 2 )
                {
                    notes.push_back( unsupported( "3 色以上のグラデーション(2 色だけ)" ) );
                    return false;
                }
                patch.gradient( linear_gradient{ stops[ 0 ], stops[ 1 ], given ? *given : 180.0f } );
                return true;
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

            // 影 1 つ: [inset] x y [ぼかし [広げる]] 色(色は前でも後でもよい)。inset は nullopt を返し inset にマークを付ける
            std::optional<shadow_style> parse_shadow( std::string_view item, bool& inset, bool& missing_color )
            {
                std::vector<float> lengths;
                std::optional<color> fill;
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
                missing_color = !fill;
                if( inset || !fill )
                {
                    return std::nullopt;
                }
                lengths.resize( 4, 0.0f );
                return shadow_style{ .shadow = *fill, .offset = glm::vec2( lengths[ 0 ], lengths[ 1 ] ), .blur = lengths[ 2 ], .spread = lengths[ 3 ] };
            }

            // box-shadow: none か 影, …(影は 1 つだけ描く。inset と 2 つ目からは対応していない)
            bool apply_box_shadow( style_patch& patch, std::string_view value, style_notes& notes )
            {
                if( iequals( trim( value ), "none" ) )
                {
                    patch.shadow( std::nullopt );
                    return true;
                }
                std::optional<shadow_style> drawn;
                std::size_t count = 0;
                for( const std::string_view item : split( value, ',' ) )
                {
                    bool inset = false;
                    bool missing_color = false;
                    const std::optional<shadow_style> s = parse_shadow( item, inset, missing_color );
                    if( !s && !inset && !missing_color )
                    {
                        notes.clear();
                        return false;   // 書き間違い
                    }
                    ++count;
                    if( inset )
                    {
                        notes.push_back( unsupported( "box-shadow の inset(内側の影は描けない)" ) );
                    }
                    else if( missing_color )
                    {
                        notes.push_back( unsupported( "影の色の省略(currentColor。色を書く)" ) );
                    }
                    else if( !drawn )
                    {
                        drawn = s;
                    }
                    else
                    {
                        notes.push_back( unsupported( "box-shadow の 2 つ目からの影(最初の 1 つだけ描く)" ) );
                    }
                }
                if( !drawn )
                {
                    return false;
                }
                patch.shadow( drawn );
                return count > 0;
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

            // font: [太さ] 大きさ[/行の高さ] 系統(CSS の省略形のうち nss が持つ項目。斜体・small-caps・幅は対応していない)。
            // 省いた太さ・行の高さは既定の値に戻す(CSS と同じ。太さの既定はフォントの太さ)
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
                    else if( iequals( word, "italic" ) || iequals( word, "oblique" ) || iequals( word, "small-caps" ) || iends_with( word, "condensed" ) ||
                             iends_with( word, "expanded" ) )
                    {
                        notes.push_back( unsupported( std::format( "font の {}(斜体・small-caps・幅は無い)", word ) ) );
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
                patch.font_size( *size ).font_weight( weight.value_or( text_content{}.weight ) ).line_height( *leading ).font_family( std::move( *family ) );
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

            bool known_property( std::string_view name ) noexcept;   // 下の表にある項目か
            bool css_property( std::string_view name ) noexcept;     // CSS の(nss に無い)項目か

            // transition の項目の名前(border-width・border-color は 4 辺の項目)
            std::vector<style_property> transition_properties( std::string_view name )
            {
                if( iequals( name, "border-width" ) || iequals( name, "border-color" ) )
                {
                    const auto& group = iequals( name, "border-width" ) ? border_width_properties : border_color_properties;
                    return { group.begin(), group.end() };
                }
                if( const auto property = parse_keyword( name, transition_keywords ) )
                {
                    return { *property };
                }
                return {};
            }

            // transition: none か [項目] [時間] [曲線] [遅れ], …(順は問わない。時間は 1 つ目が長さ、2 つ目が遅れ。項目を省くと all)。
            // 動かせない・知らない項目の組はその組だけ捨てて知らせ、残りを使う(CSS と同じ)
            bool apply_transition( style_patch& patch, std::string_view value, style_notes& notes )
            {
                if( iequals( trim( value ), "none" ) )
                {
                    patch.no_transition();
                    return true;
                }
                std::vector<transition_spec> parsed;
                for( const std::string_view item : split( value, ',' ) )
                {
                    std::string_view name;
                    transition_spec spec;
                    u32 times = 0;
                    bool curve_given = false;
                    bool steps = false;
                    const std::vector<std::string_view> parts = split( item, ' ' );
                    if( parts.empty() )
                    {
                        return false;
                    }
                    for( const std::string_view part : parts )
                    {
                        if( const auto seconds = parse_seconds( part ) )
                        {
                            if( times == 2 )
                            {
                                return false;
                            }
                            ( times++ == 0 ? spec.duration : spec.delay ) = *seconds;
                        }
                        else if( const auto curve = parse_easing( part ); curve && !curve_given )
                        {
                            spec.curve = *curve;
                            curve_given = true;
                        }
                        else if( ( istarts_with( part, "steps(" ) || iequals( part, "step-start" ) || iequals( part, "step-end" ) ) && !curve_given )
                        {
                            steps = true;
                            curve_given = true;
                        }
                        else if( name.empty() && !parse_easing( part ) )
                        {
                            name = part;
                        }
                        else
                        {
                            return false;
                        }
                    }
                    if( iequals( name, "none" ) )
                    {
                        return false;   // none は 1 つだけで書く
                    }
                    if( steps )
                    {
                        notes.push_back( unsupported( std::format( "transition の曲線 steps()・step-start・step-end(\"{}\" を捨てる)", trim( item ) ) ) );
                        continue;
                    }
                    const std::vector<style_property> properties = name.empty() ? std::vector{ style_property::count } : transition_properties( name );
                    if( properties.empty() )
                    {
                        if( known_property( name ) || css_property( name ) )
                        {
                            notes.push_back( unsupported( std::format( "{} のトランジション(動かせるのは色・不透明度・角の半径・枠線・影・変形。\"{}\" を捨てる)", name,
                                                                       trim( item ) ) ) );
                        }
                        else
                        {
                            notes.push_back( std::format( "transition の項目 {} を知りません(\"{}\" を捨てる)", name, trim( item ) ) );
                        }
                        continue;
                    }
                    for( const style_property p : properties )
                    {
                        spec.property = p;
                        parsed.push_back( spec );
                    }
                }
                patch.no_transition();
                for( const transition_spec& t : parsed )
                {
                    patch.transition( t.property, t.duration, t.curve, t.delay );
                }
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

            // transform: none / translate( x[, y] ) translateX( x ) translateY( y ) scale( s[, sy] ) scaleX( s ) scaleY( s ) rotate( 角度 )
            // (空白で並べる。順は問わず、移動は足し、倍率は掛け、角度は足す)
            bool apply_transform( style_patch& patch, std::string_view value, style_notes& )
            {
                transform_style t;
                if( !iequals( trim( value ), "none" ) )
                {
                    for( const std::string_view item : split( value, ' ' ) )
                    {
                        const std::size_t open = item.find( '(' );
                        if( open == std::string_view::npos || item.back() != ')' )
                        {
                            return false;
                        }
                        const std::string_view name = trim( item.substr( 0, open ) );
                        const auto args = function_arguments( item, name );
                        if( !args || args->empty() || args->size() > 2 )
                        {
                            return false;
                        }
                        if( iequals( name, "rotate" ) )
                        {
                            const auto angle = args->size() == 1 ? parse_angle( ( *args )[ 0 ] ) : std::nullopt;
                            if( !angle )
                            {
                                return false;
                            }
                            t.rotate += *angle;
                            continue;
                        }
                        const bool is_scale = istarts_with( name, "scale" );
                        float v[ 2 ] = {};
                        for( std::size_t k = 0; k < args->size(); ++k )
                        {
                            const auto n = is_scale ? parse_number( ( *args )[ k ] ) : parse_pixels( ( *args )[ k ] );
                            if( !n )
                            {
                                return false;
                            }
                            v[ k ] = *n;
                        }
                        const bool two = args->size() == 2;
                        if( iequals( name, "translate" ) )
                        {
                            t.translate += glm::vec2( v[ 0 ], two ? v[ 1 ] : 0.0f );
                        }
                        else if( iequals( name, "translateX" ) && !two )
                        {
                            t.translate.x += v[ 0 ];
                        }
                        else if( iequals( name, "translateY" ) && !two )
                        {
                            t.translate.y += v[ 0 ];
                        }
                        else if( iequals( name, "scale" ) )
                        {
                            t.scale *= glm::vec2( v[ 0 ], two ? v[ 1 ] : v[ 0 ] );
                        }
                        else if( iequals( name, "scaleX" ) && !two )
                        {
                            t.scale.x *= v[ 0 ];
                        }
                        else if( iequals( name, "scaleY" ) && !two )
                        {
                            t.scale.y *= v[ 0 ];
                        }
                        else
                        {
                            return false;
                        }
                    }
                }
                patch.transform( t );
                return true;
            }

            // translate: none か x [y [z]](CSS の個別の性質。z は 0 だけ)
            bool apply_translate( style_patch& patch, std::string_view value, style_notes& notes )
            {
                if( iequals( trim( value ), "none" ) )
                {
                    patch.translate( glm::vec2( 0.0f ) );
                    return true;
                }
                const std::vector<std::string_view> parts = split( value, ' ' );
                if( parts.empty() || parts.size() > 3 )
                {
                    return false;
                }
                std::array<float, 3> v{};
                for( std::size_t i = 0; i < parts.size(); ++i )
                {
                    const auto p = parse_pixels( parts[ i ] );
                    if( !p )
                    {
                        return false;
                    }
                    v[ i ] = *p;
                }
                if( v[ 2 ] != 0.0f )
                {
                    notes.push_back( unsupported( "translate の z(奥行きは無い)" ) );
                    return false;
                }
                patch.translate( glm::vec2( v[ 0 ], v[ 1 ] ) );
                return true;
            }

            // scale: none か x [y [z]](数か割合。y を省くと x と同じ。z は 1 だけ)
            bool apply_scale( style_patch& patch, std::string_view value, style_notes& notes )
            {
                if( iequals( trim( value ), "none" ) )
                {
                    patch.scale( glm::vec2( 1.0f ) );
                    return true;
                }
                const std::vector<std::string_view> parts = split( value, ' ' );
                if( parts.empty() || parts.size() > 3 )
                {
                    return false;
                }
                std::array<float, 3> v{ 1.0f, 1.0f, 1.0f };
                for( std::size_t i = 0; i < parts.size(); ++i )
                {
                    const auto p = parse_fraction( parts[ i ] );
                    if( !p )
                    {
                        return false;
                    }
                    v[ i ] = *p;
                }
                if( parts.size() == 1 )
                {
                    v[ 1 ] = v[ 0 ];
                }
                if( v[ 2 ] != 1.0f )
                {
                    notes.push_back( unsupported( "scale の z(奥行きは無い)" ) );
                    return false;
                }
                patch.scale( glm::vec2( v[ 0 ], v[ 1 ] ) );
                return true;
            }

            // rotate: none か 角度(z 角度 も同じ。x・y と軸の向きは対応していない)
            bool apply_rotate( style_patch& patch, std::string_view value, style_notes& notes )
            {
                if( iequals( trim( value ), "none" ) )
                {
                    patch.rotate( 0.0f );
                    return true;
                }
                std::vector<std::string_view> parts = split( value, ' ' );
                std::erase_if( parts, []( std::string_view p ) { return iequals( p, "z" ); } );
                if( parts.size() == 1 )
                {
                    if( const auto angle = parse_angle( parts[ 0 ] ) )
                    {
                        patch.rotate( *angle );
                        return true;
                    }
                    return false;
                }
                if( parts.size() == 2 || parts.size() == 4 )
                {
                    notes.push_back( unsupported( "rotate の軸(x・y・向き。画面の中で回すだけ)" ) );
                }
                return false;
            }

            // transform-origin: 割合 か left / center / right と top / center / bottom(1〜2 個。1 個なら縦は center)
            bool apply_transform_origin( style_patch& patch, std::string_view value, style_notes& )
            {
                const std::vector<std::string_view> parts = split( value, ' ' );
                if( parts.empty() || parts.size() > 2 )
                {
                    return false;
                }
                const auto axis_value = [ & ]( std::string_view s, bool vertical ) -> std::optional<float> {
                    s = trim( s );
                    if( iequals( s, "center" ) )
                    {
                        return 0.5f;
                    }
                    if( iequals( s, vertical ? "top" : "left" ) )
                    {
                        return 0.0f;
                    }
                    if( iequals( s, vertical ? "bottom" : "right" ) )
                    {
                        return 1.0f;
                    }
                    if( s.ends_with( '%' ) )
                    {
                        const auto v = parse_number( s.substr( 0, s.size() - 1 ) );
                        return v ? std::optional<float>( *v / 100.0f ) : std::nullopt;
                    }
                    return std::nullopt;
                };
                // 1 個で top / bottom なら縦の値
                if( parts.size() == 1 && ( iequals( trim( parts[ 0 ] ), "top" ) || iequals( trim( parts[ 0 ] ), "bottom" ) ) )
                {
                    patch.transform_origin( glm::vec2( 0.5f, *axis_value( parts[ 0 ], true ) ) );
                    return true;
                }
                const auto x = axis_value( parts[ 0 ], false );
                const auto y = parts.size() == 2 ? axis_value( parts[ 1 ], true ) : std::optional<float>( 0.5f );
                if( !x || !y )
                {
                    return false;
                }
                patch.transform_origin( glm::vec2( *x, *y ) );
                return true;
            }

            constexpr keyword<animation_fill> fill_keywords[] = { { "none", animation_fill::none },
                                                                  { "forwards", animation_fill::forwards },
                                                                  { "backwards", animation_fill::backwards },
                                                                  { "both", animation_fill::both } };

            // animation の 1 つ分(カンマで区切った 1 項目)。時間は1つ目が長さ、2 つ目が遅れ。名前は曲線・回数などの言葉でない1つ
            std::optional<animation_spec> parse_animation_item( std::string_view item )
            {
                animation_spec spec;
                u32 times = 0;
                for( const std::string_view part : split( item, ' ' ) )
                {
                    if( const auto seconds = parse_seconds( part ) )
                    {
                        if( times == 2 )
                        {
                            return std::nullopt;
                        }
                        ( times++ == 0 ? spec.duration : spec.delay ) = *seconds;
                    }
                    else if( const auto curve = parse_easing( part ) )
                    {
                        spec.curve = *curve;
                    }
                    else if( iequals( part, "infinite" ) )
                    {
                        spec.iterations = std::numeric_limits<float>::infinity();
                    }
                    else if( const auto count = parse_number( part ) )
                    {
                        if( *count < 0.0f )
                        {
                            return std::nullopt;
                        }
                        spec.iterations = *count;
                    }
                    else if( iequals( part, "normal" ) || iequals( part, "alternate" ) )
                    {
                        spec.alternate = iequals( part, "alternate" );
                    }
                    else if( const auto fill = parse_keyword( part, fill_keywords ) )
                    {
                        spec.fill = *fill;
                    }
                    else if( spec.name.empty() )
                    {
                        spec.name = part;
                    }
                    else
                    {
                        return std::nullopt;
                    }
                }
                if( spec.name.empty() || times == 0 )
                {
                    return std::nullopt;
                }
                return spec;
            }

            // animation: none / 名前 時間 [曲線] [遅れ] [回数 / infinite] [normal / alternate] [none / forwards / backwards / both], …
            bool apply_animation( style_patch& patch, std::string_view value, style_notes& )
            {
                if( iequals( trim( value ), "none" ) )
                {
                    patch.no_animation();
                    return true;
                }
                std::vector<animation_spec> parsed;
                for( const std::string_view item : split( value, ',' ) )
                {
                    std::optional<animation_spec> spec = parse_animation_item( item );
                    if( !spec )
                    {
                        return false;
                    }
                    parsed.push_back( std::move( *spec ) );
                }
                patch.no_animation();
                for( animation_spec& spec : parsed )
                {
                    patch.animation( std::move( spec ) );
                }
                return true;
            }

            // 書いた並びの名前(エディタの選択肢。同じ意味の別名も入る)
            template <const auto& Keywords>
            constexpr auto make_keyword_names() noexcept
            {
                std::array<std::string_view, std::size( Keywords )> names{};
                for( std::size_t i = 0; i < names.size(); ++i )
                {
                    names[ i ] = Keywords[ i ].name;
                }
                return names;
            }
            template <const auto& Keywords>
            constexpr auto keyword_names = make_keyword_names<Keywords>();
            constexpr std::string_view bool_names[] = { "true", "false" };

            struct property_parser
            {
                std::string_view name;
                apply_fn apply;
                std::string_view initial;   // 既定の値(読める値。initial / unset で戻す項目を、これを読んで求める)
                style_value_kind kind = style_value_kind::other;   // エディタの入力の助け(style_properties())
                std::span<const std::string_view> keywords;         // kind が keyword のとき
            };

            using P = style_patch;
            using K = style_value_kind;
            constexpr property_parser property_parsers[] = {
                // レイアウト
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
                { "overflow", assign_keyword<overflow_keywords, &P::overflow>, "visible", K::keyword, keyword_names<overflow_keywords> },
                { "scrollbar-gutter", assign_keyword<gutter_keywords, &P::scrollbar_gutter>, "auto", K::keyword, keyword_names<gutter_keywords> },
                { "flex", apply_flex, "0 1 auto", K::other },
                { "flex-grow", assign<parse_number, &P::flex_grow>, "0", K::number },
                { "flex-shrink", assign<parse_number, &P::flex_shrink>, "1", K::number },
                { "flex-basis", assign<parse_length, &P::flex_basis>, "auto", K::length },
                { "width", assign<parse_length, &P::width>, "auto", K::length },
                { "height", assign<parse_length, &P::height>, "auto", K::length },
                { "min-width", assign<parse_length, &P::min_width>, "auto", K::length },
                { "min-height", assign<parse_length, &P::min_height>, "auto", K::length },
                { "max-width", assign<parse_max_length, &P::max_width>, "none", K::length },
                { "max-height", assign<parse_max_length, &P::max_height>, "none", K::length },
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
                // 見た目
                { "background", apply_background, "none", K::other },
                { "background-color", apply_background_color, "transparent", K::color },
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
                { "opacity", assign<parse_fraction, &P::opacity>, "1", K::number },
                { "visibility", assign_keyword<visibility_keywords, &P::visible>, "visible", K::keyword, keyword_names<visibility_keywords> },
                { "color", assign<parse_color, &P::text_color>, "transparent", K::color },
                { "cursor", assign_keyword<cursor_keywords, &P::cursor>, "auto", K::keyword, keyword_names<cursor_keywords> },
                { "pointer-events", assign_keyword<pointer_events_keywords, &P::hit_testable>, "auto", K::keyword, keyword_names<pointer_events_keywords> },
                { "focusable", assign<parse_bool, &P::focusable>, "false", K::keyword, bool_names },
                { "draggable", assign<parse_bool, &P::draggable>, "false", K::keyword, bool_names },
                // 文字
                { "font", apply_font, "16px initial", K::other },
                { "font-size", assign<parse_font_size, &P::font_size>, "16px", K::length },
                { "font-weight", apply_font_weight, "normal", K::number },
                { "font-family", apply_font_family, "initial", K::other },
                { "line-height", assign<parse_line_height, &P::line_height>, "normal", K::number },
                { "text-align", assign_keyword<text_align_keywords, &P::text_align>, "start", K::keyword, keyword_names<text_align_keywords> },
                { "white-space", assign_keyword<white_space_keywords, &P::text_wrap>, "normal", K::keyword, keyword_names<white_space_keywords> },
                { "text-outline", apply_text_effect<&P::text_outline_width, &P::text_outline>, "none", K::other },
                { "text-glow", apply_text_effect<&P::text_glow_radius, &P::text_glow>, "none", K::other },
                { "text-decoration", apply_text_decoration, "none", K::other },
                { "transform", apply_transform, "none", K::other },
                { "translate", apply_translate, "none", K::other },
                { "scale", apply_scale, "none", K::other },
                { "rotate", apply_rotate, "none", K::other },
                { "transform-origin", apply_transform_origin, "center", K::other },
                { "animation", apply_animation, "none", K::other },
                { "text-decoration-color", assign<parse_color, &P::text_decoration_color>, "transparent", K::color },
                // トランジション
                { "transition", apply_transition, "none", K::other },
            };

            const property_parser* find_parser( std::string_view name ) noexcept
            {
                const auto it = std::ranges::find_if( property_parsers, [ & ]( const property_parser& p ) { return iequals( p.name, name ); } );
                return it != std::end( property_parsers ) ? &*it : nullptr;
            }

            bool known_property( std::string_view name ) noexcept
            {
                return find_parser( name ) != nullptr;
            }

            // CSS にあって nss に無い、よく使う項目(書き間違いと分けて知らせる)
            constexpr std::string_view css_properties[] = {
                "z-index", "order", "float", "clear", "letter-spacing", "word-spacing", "text-overflow", "text-shadow", "text-transform", "text-indent",
                "outline", "outline-width", "outline-color", "outline-style", "outline-offset", "overflow-x", "overflow-y", "overflow-wrap", "word-break",
                "word-wrap", "vertical-align", "list-style", "content", "quotes", "filter", "backdrop-filter", "mix-blend-mode", "clip-path", "mask",
                "background-image", "background-size", "background-position", "background-repeat", "background-clip", "background-origin",
                "background-attachment", "background-blend-mode", "border-image", "border-spacing", "border-collapse", "border-top-left-radius",
                "border-top-right-radius", "border-bottom-left-radius", "border-bottom-right-radius", "font-style", "font-variant", "font-stretch",
                "font-feature-settings", "font-kerning", "font-synthesis", "font-variation-settings", "text-decoration-line", "text-decoration-style",
                "text-decoration-thickness", "text-underline-offset", "text-align-last", "text-rendering", "grid-template-areas", "grid-area", "grid-template",
                "grid", "grid-column-start", "grid-column-end", "grid-row-start", "grid-row-end", "transition-property", "transition-duration",
                "transition-timing-function", "transition-delay", "transition-behavior", "animation-name", "animation-duration", "animation-timing-function",
                "animation-delay", "animation-iteration-count", "animation-direction", "animation-fill-mode", "animation-play-state", "will-change", "contain",
                "content-visibility", "aspect-ratio", "object-fit", "object-position", "resize", "user-select", "appearance", "caret-color", "accent-color",
                "scroll-behavior", "scrollbar-width", "scrollbar-color", "table-layout", "direction", "writing-mode", "unicode-bidi", "hyphens", "tab-size",
                "text-wrap", "isolation", "perspective", "perspective-origin", "backface-visibility", "transform-style", "transform-box", "inset-inline",
                "inset-block", "margin-inline", "margin-block", "padding-inline", "padding-block", "inline-size", "block-size", "min-inline-size",
                "max-inline-size", "min-block-size", "max-block-size", "columns", "column-count", "column-width", "column-rule", "counter-reset",
                "counter-increment", "image-rendering", "touch-action", "line-clamp", "box-decoration-break", "overscroll-behavior", "scroll-snap-type",
                "scroll-snap-align", "scroll-margin", "scroll-padding", "all", "zoom", "justify-tracks", "align-tracks",
            };

            bool css_property( std::string_view name ) noexcept
            {
                return std::ranges::any_of( css_properties, [ & ]( std::string_view p ) { return iequals( p, name ); } ) || name.starts_with( "-" );
            }

            // 知らない項目の知らせ(CSS の項目なら対応していないと分けて書く)
            std::string unknown_property( std::string_view name )
            {
                if( name.starts_with( "--" ) )
                {
                    return unsupported( std::format( "CSS 変数 {}(nss の変数は $名前: 値; と書き、$名前 で使う)", name ) );
                }
                if( name.starts_with( "-" ) )
                {
                    return unsupported( std::format( "ベンダー接頭辞の付いた項目 {}", name ) );
                }
                if( css_property( name ) )
                {
                    return unsupported( std::format( "項目 {}", name ) );
                }
                return std::format( "知らない項目 {}", name );
            }

            // --- initial / inherit / unset(すべての項目で書ける CSS の言葉) ---

            // initial は既定の値に戻し、inherit は親の値にする。unset は受け継ぐ項目(is_inherited)なら inherit、ほかは initial
            bool apply_wide_keyword( style_patch& patch, const property_parser& parser, std::string_view word, style_notes& notes )
            {
                if( iequals( word, "revert" ) || iequals( word, "revert-layer" ) )
                {
                    notes.push_back( unsupported( std::format( "{}(元に戻すレイヤーは無い。initial か inherit を使う)", word ) ) );
                    return false;
                }
                style_patch sample;
                style_notes ignored;
                parser.apply( sample, parser.initial, ignored );
                const style_property_set& properties = sample.properties();
                if( iequals( word, "inherit" ) )
                {
                    patch.inherit( properties );
                }
                else if( iequals( word, "unset" ) )
                {
                    style_property_set inherited;
                    properties.for_each( [ & ]( style_property p ) {
                        if( is_inherited( p ) )
                        {
                            inherited.insert( p );
                        }
                    } );
                    patch.reset( properties - inherited );
                    patch.inherit( inherited );
                }
                else
                {
                    patch.reset( properties );
                }
                if( sample.has_transitions() )
                {
                    patch.no_transition();
                }
                if( sample.has_animations() )
                {
                    patch.no_animation();
                }
                return true;
            }

            bool wide_keyword( std::string_view value ) noexcept
            {
                constexpr std::string_view words[] = { "initial", "inherit", "unset", "revert", "revert-layer" };
                return std::ranges::any_of( words, [ & ]( std::string_view w ) { return iequals( value, w ); } );
            }

            // --- 読めない値の理由(CSS では書けるが nss では対応していない物) ---

            // 項目の言葉のうち CSS にあって nss に無い物(properties と words は空白で区切った並び)
            struct keyword_hint
            {
                std::string_view properties;
                std::string_view words;
                std::string_view hint;
            };
            constexpr keyword_hint keyword_hints[] = {
                { "display", "block inline inline-block inline-flex inline-grid contents table table-row table-cell table-column list-item flow-root run-in ruby",
                  "流し込みのレイアウトは無い。flex か grid で書く" },
                { "position", "fixed sticky", "absolute で書く。基準はいつも直接の親" },
                { "overflow", "clip overlay", "visible・hidden・scroll・auto だけ" },
                { "text-align", "justify justify-all match-parent", "start・center・end・left・right だけ" },
                { "white-space", "pre pre-wrap pre-line break-spaces", "normal・nowrap だけ" },
                { "font-weight", "bolder lighter", "相対の太さは無い。数か normal・bold で書く" },
                { "font-size", "xx-small x-small small medium large x-large xx-large xxx-large larger smaller", "px・em・rem・% で書く" },
                { "justify-content align-content place-content", "left right safe unsafe baseline first last", "start・center・end・space-* などで書く" },
                { "align-items align-self justify-items justify-self place-items place-self", "baseline first last safe unsafe left right legacy anchor-center",
                  "start・center・end・stretch で書く" },
                { "grid-auto-flow", "dense", "row・column だけ" },
                { "animation", "reverse alternate-reverse paused running", "向きは normal・alternate だけ。止める状態は無い" },
                { "transition animation", "step-start step-end", "曲線は 3 次ベジェだけ" },
                { "cursor",
                  "context-menu help progress wait cell crosshair vertical-text alias copy no-drop grab grabbing all-scroll col-resize row-resize zoom-in "
                  "zoom-out",
                  "platform::cursor_shape にある形だけ" },
                { "flex-basis flex", "content fit-content min-content max-content", "長さ・割合・auto で書く" },
                { "width height min-width min-height max-width max-height", "min-content max-content fit-content stretch", "長さ・割合・auto で書く" },
                { "text-decoration", "overline wavy dotted dashed double blink", "underline・line-through だけ" },
                { "visibility pointer-events", "visiblepainted visiblefill visiblestroke painted fill stroke all", "auto・none だけ" },
            };

            // 関数のうち CSS にあって nss に無い物
            constexpr keyword_hint function_hints[] = {
                { "", "calc min max clamp round mod rem abs sign", "式は無い。値を書く" },
                { "", "var env attr", "nss の変数は $名前" },
                { "", "url image-set image cross-fade element radial-gradient conic-gradient repeating-linear-gradient repeating-radial-gradient "
                      "repeating-conic-gradient",
                  "画像とこの塗りは無い" },
                { "", "color-mix lab lch oklab oklch hwb color light-dark device-cmyk", "色は #・rgb()・hsl()・名前で書く" },
                { "", "steps", "曲線は 3 次ベジェだけ" },
                { "", "skew skewx skewy matrix matrix3d translate3d translatez scale3d scalez rotatex rotatey rotatez rotate3d perspective",
                  "変形は translate・scale・rotate だけ" },
                { "", "fit-content", "長さ・割合・auto で書く" },
            };

            // 単位のうち CSS にあって nss に無い物
            constexpr keyword_hint unit_hints[] = {
                { "", "ex ch ic cap lh rlh", "字の大きさの単位は em と rem だけ" },
                { "", "vw vh vi vb vmin vmax svw svh lvw lvh dvw dvh cqw cqh cqi cqb cqmin cqmax", "画面の大きさの単位は無い。% か px で書く" },
                { "", "cm mm q in pt pc", "px で書く" },
            };

            bool in_list( std::string_view list, std::string_view word ) noexcept
            {
                for( const std::string_view w : split( list, ' ' ) )
                {
                    if( iequals( w, word ) )
                    {
                        return true;
                    }
                }
                return false;
            }

            // 割合を書ける項目(ほかの項目の % は対応していない)
            bool accepts_percent( std::string_view name ) noexcept
            {
                return in_list( "width height min-width min-height max-width max-height flex-basis flex grid-template-columns grid-template-rows "
                                "grid-auto-columns grid-auto-rows transform-origin opacity scale",
                                name );
            }

            // 値を語に分ける(空白・カンマ・/・括弧で区切る)。関数の名前は ( の前の語。top は括弧の外の語か
            struct value_word
            {
                std::string_view text;
                bool function = false;
                bool top = false;
            };
            std::vector<value_word> value_words( std::string_view value )
            {
                std::vector<value_word> words;
                int depth = 0;
                std::size_t begin = 0;
                for( std::size_t i = 0; i <= value.size(); ++i )
                {
                    const char c = i < value.size() ? value[ i ] : ' ';
                    if( c == ' ' || c == '\t' || c == ',' || c == '/' || c == '(' || c == ')' )
                    {
                        if( i > begin )
                        {
                            words.push_back( { value.substr( begin, i - begin ), c == '(', depth == 0 } );
                        }
                        depth += c == '(' ? 1 : c == ')' ? -1 : 0;
                        begin = i + 1;
                    }
                }
                return words;
            }

            // 読めなかった値の、CSS では書けるが nss では対応していない理由(無ければ書き間違い)
            std::optional<std::string> diagnose_value( std::string_view name, std::string_view value )
            {
                const std::vector<value_word> words = value_words( value );
                for( const value_word& w : words )
                {
                    if( w.function )
                    {
                        for( const keyword_hint& h : function_hints )
                        {
                            if( in_list( h.words, w.text ) )
                            {
                                return std::format( "関数 {}()({})", w.text, h.hint );
                            }
                        }
                        continue;
                    }
                    if( iequals( w.text, "currentcolor" ) )
                    {
                        return std::string( "currentColor(色を書く)" );
                    }
                    for( const keyword_hint& h : keyword_hints )
                    {
                        if( in_list( h.properties, name ) && in_list( h.words, w.text ) )
                        {
                            return std::format( "{}: {}({})", name, w.text, h.hint );
                        }
                    }
                    // 数と単位
                    std::size_t digits = w.text.find_first_not_of( "+-0123456789." );
                    if( digits == 0 || digits == std::string_view::npos || !parse_number( w.text.substr( 0, digits ) ) )
                    {
                        continue;
                    }
                    const std::string_view unit = w.text.substr( digits );
                    for( const keyword_hint& h : unit_hints )
                    {
                        if( in_list( h.words, unit ) )
                        {
                            return std::format( "単位 {}({})", unit, h.hint );
                        }
                    }
                    if( unit == "%" && ( w.top ? !accepts_percent( name ) : name == "transform" ) )
                    {
                        return std::format( "{} の割合 {}(px で書く)", name, w.text );
                    }
                    if( name == "transform-origin" && parse_pixels( w.text ) )
                    {
                        return std::format( "transform-origin の長さ {}(割合と left・center・right などの言葉だけ)", w.text );
                    }
                }
                if( name == "overflow" && words.size() == 2 )
                {
                    return std::string( "overflow の縦横別の値(縦横同じ 1 つだけ)" );
                }
                return std::nullopt;
            }
        }

        bool strip_important( std::string_view& value ) noexcept
        {
            std::string_view v = trim( value );
            if( !iends_with( v, "important" ) )
            {
                return false;
            }
            const std::string_view rest = trim( v.substr( 0, v.size() - 9 ) );
            if( !rest.ends_with( '!' ) )
            {
                return false;
            }
            value = trim( rest.substr( 0, rest.size() - 1 ) );
            return true;
        }

        // 1 つの宣言を patch に書く。知らせは「項目: 理由」の形で messages に足す
        bool apply_declaration( style_patch& patch, std::string_view name_text, std::string_view value_text, std::vector<std::string>& messages )
        {
            const std::string name = to_lower( trim( name_text ) );
            const std::string_view value = trim( value_text );
            const property_parser* parser = find_parser( name );
            if( !parser )
            {
                messages.push_back( unknown_property( name ) );
                return false;
            }
            style_notes notes;
            take_font_relative();
            const bool applied = wide_keyword( value ) ? apply_wide_keyword( patch, *parser, value, notes ) : parser->apply( patch, value, notes );
            if( take_font_relative() && applied )
            {
                patch.add_font_relative( name, value );   // 重ねるときに字の大きさで読み直す
            }
            for( const std::string& note : notes )
            {
                messages.push_back( std::format( "{}: {}", name, note ) );
            }
            if( applied || !notes.empty() )
            {
                return applied;
            }
            if( const auto why = diagnose_value( name, value ) )
            {
                messages.push_back( std::format( "{}: {}{}", name, unsupported_prefix, *why ) );
                return false;
            }
            messages.push_back( std::format( "{} の値 \"{}\" を読めません", name, value ) );
            return false;
        }
    }

    namespace
    {
        constexpr auto property_infos = [] {
            std::array<style_property_info, std::size( detail::property_parsers )> infos{};
            for( std::size_t i = 0; i < infos.size(); ++i )
            {
                const auto& p = detail::property_parsers[ i ];
                infos[ i ] = { .name = p.name, .kind = p.kind, .keywords = p.keywords };
            }
            return infos;
        }();
    }

    std::span<const style_property_info> style_properties() noexcept
    {
        return property_infos;
    }

    const style_property_info* find_style_property( std::string_view name ) noexcept
    {
        const auto it = std::ranges::find( property_infos, name, &style_property_info::name );
        return it != property_infos.end() ? &*it : nullptr;
    }

    std::vector<std::string> parse_style_declarations( std::string_view text, style_patch& patch )
    {
        std::vector<std::string> errors;
        for( const std::string_view declaration : detail::split( text, ';' ) )
        {
            if( detail::trim( declaration ).empty() )
            {
                continue;
            }
            const std::size_t colon = declaration.find( ':' );
            if( colon == std::string_view::npos )
            {
                errors.push_back( std::format( "\"{}\" は 項目: 値 の形ではありません", detail::trim( declaration ) ) );
                continue;
            }
            const std::string_view name = detail::trim( declaration.substr( 0, colon ) );
            std::string_view value = declaration.substr( colon + 1 );
            const bool important = detail::strip_important( value );
            style_patch one;
            if( !detail::apply_declaration( one, name, value, errors ) )
            {
                continue;
            }
            if( important )
            {
                one.make_important();
            }
            if( one.has_transitions() || one.has_animations() )
            {
                errors.push_back( std::format( "{} はここには書けません(規則に書きます)", name ) );
                continue;
            }
            patch.merge( one );
        }
        return errors;
    }

    std::optional<color> parse_style_color( std::string_view text ) noexcept
    {
        return detail::parse_color( text );
    }
}
