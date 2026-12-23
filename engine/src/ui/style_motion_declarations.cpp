// 宣言を読む: 変形・トランジション・キーフレームのアニメーション

#include "ui/style_declarations.h"

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ne::ui::detail
{
    namespace
    {
        // transition の項目の名前が指す、動かせる項目(省略形ならその全部。無ければ空)。all は count
        std::vector<style_property> transition_properties( std::string_view name )
        {
            std::vector<style_property> out;
            if( iequals( name, "all" ) )
            {
                out.push_back( style_property::count );
            }
            else if( const property_parser* parser = find_parser( name ) )
            {
                written_properties( *parser ).for_each( [ & ]( style_property p ) {
                    if( is_animatable( p ) )
                    {
                        out.push_back( p );
                    }
                } );
            }
            return out;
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
                    if( find_parser( name ) || css_property( name ) )
                    {
                        notes.push_back( unsupported( std::format( "{} のトランジション(動かせるのは色・不透明度・角の半径・枠線・影・変形・大きさ・余白・位置。\"{}\" を捨てる)", name,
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
                    const bool two = args->size() == 2;
                    if( istarts_with( name, "translate" ) )
                    {
                        const auto first = parse_offset( ( *args )[ 0 ] );
                        const auto second = two ? parse_offset( ( *args )[ 1 ] ) : std::optional<offset_length>( offset_length{} );
                        if( !first || !second )
                        {
                            return false;
                        }
                        if( iequals( name, "translate" ) )
                        {
                            t.translate = t.translate + offset_2d( *first, *second );
                        }
                        else if( iequals( name, "translateX" ) && !two )
                        {
                            t.translate.x = t.translate.x + *first;
                        }
                        else if( iequals( name, "translateY" ) && !two )
                        {
                            t.translate.y = t.translate.y + *first;
                        }
                        else
                        {
                            return false;
                        }
                        continue;
                    }
                    float v[ 2 ] = {};
                    for( std::size_t k = 0; k < args->size(); ++k )
                    {
                        const auto n = parse_fraction( ( *args )[ k ] );   // 数か割合
                        if( !n )
                        {
                            return false;
                        }
                        v[ k ] = *n;
                    }
                    if( iequals( name, "scale" ) )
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

        // translate: none か x [y [z]](CSS の個別の性質。長さか、要素自身の大きさに対する割合。z は 0 だけ)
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
            std::array<offset_length, 3> v{};
            for( std::size_t i = 0; i < parts.size(); ++i )
            {
                const auto p = parse_offset( parts[ i ] );
                if( !p )
                {
                    return false;
                }
                v[ i ] = *p;
            }
            if( v[ 2 ] != offset_length{} )
            {
                notes.push_back( unsupported( "translate の z(奥行きは無い)" ) );
                return false;
            }
            patch.translate( offset_2d( v[ 0 ], v[ 1 ] ) );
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
                if( const auto word = position_keyword( s, vertical ) )
                {
                    return word;
                }
                return trim( s ).ends_with( '%' ) ? parse_fraction( s ) : std::nullopt;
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

        using P = style_patch;
        using K = style_value_kind;
        constexpr property_parser parsers[] = {
            { "transform", apply_transform, "none", K::other },
            { "translate", apply_translate, "none", K::other },
            { "scale", apply_scale, "none", K::other },
            { "rotate", apply_rotate, "none", K::other },
            { "transform-origin", apply_transform_origin, "center", K::other },
            { "animation", apply_animation, "none", K::other },
            { "transition", apply_transition, "none", K::other },
        };
    }

    std::span<const property_parser> motion_parsers() noexcept
    {
        return parsers;
    }
}
