#include "ui/animated_value.h"

#include "ne/core/assert.h"

#include <algorithm>
#include <type_traits>

namespace ne::ui
{
    namespace
    {
        template <class T, class Variant>
        constexpr bool holds = false;
        template <class T, class... Types>
        constexpr bool holds<T, std::variant<Types...>> = ( std::is_same_v<T, Types> || ... );

        // 項目の置き場所を f に渡す(Layout・Visual は const でもよい)。動かせない型の項目では呼ばない
        template <class Layout, class Visual, class F>
        void visit_property( Layout& layout, Visual& visual, style_property p, const F& f )
        {
            const auto visit = [ & ]( auto& field ) {
                if constexpr( holds<std::remove_cvref_t<decltype( field )>, animated_value> )
                {
                    f( field );
                }
            };
            switch( p )
            {
#define NE_UI_VISIT( name, member )                                                                                       \
    case style_property::name:                                                                                            \
        visit( layout.member );                                                                                           \
        break;
                NE_UI_LAYOUT_PROPERTIES( NE_UI_VISIT )
#undef NE_UI_VISIT
#define NE_UI_VISIT( name, member )                                                                                       \
    case style_property::name:                                                                                            \
        visit( visual.member );                                                                                           \
        break;
                NE_UI_VISUAL_PROPERTIES( NE_UI_VISIT )
#undef NE_UI_VISIT
            default: break;
            }
        }

        // --- 型ごとの間の値。間の形が無い組は、すぐに行き先にする ---

        float mix( float a, float b, float t ) noexcept
        {
            return glm::mix( a, b, t );
        }

        glm::vec2 mix( const glm::vec2& a, const glm::vec2& b, float t ) noexcept
        {
            return glm::mix( a, b, t );
        }

        std::optional<color> mix( const std::optional<color>& a, const std::optional<color>& b, float t )
        {
            return a && b ? std::optional<color>( mix( *a, *b, t ) ) : b;
        }

        length mix( const length& a, const length& b, float t ) noexcept
        {
            if( !interpolable( a ) || !interpolable( b ) )
            {
                return b;
            }
            if( a.kind == length::unit::pixels && b.kind == length::unit::pixels )
            {
                return length::px( glm::mix( a.value, b.value, t ) );
            }
            const auto parts = []( const length& l ) { return l.kind == length::unit::pixels ? glm::vec2( 0.0f, l.value ) : glm::vec2( l.value, l.offset ); };
            const glm::vec2 m = glm::mix( parts( a ), parts( b ), t );
            return length::percent( m.x, m.y );
        }

        offset_length mix( const offset_length& a, const offset_length& b, float t ) noexcept
        {
            return a * ( 1.0f - t ) + b * t;
        }

        offset_2d mix( const offset_2d& a, const offset_2d& b, float t ) noexcept
        {
            return a * ( 1.0f - t ) + b * t;
        }

        corner_radii mix( const corner_radii& a, const corner_radii& b, float t ) noexcept
        {
            return { glm::mix( a.top_left, b.top_left, t ), glm::mix( a.top_right, b.top_right, t ), glm::mix( a.bottom_right, b.bottom_right, t ),
                     glm::mix( a.bottom_left, b.bottom_left, t ) };
        }

        transform_style mix( const transform_style& a, const transform_style& b, float t ) noexcept
        {
            return { mix( a.translate, b.translate, t ), mix( a.scale, b.scale, t ), mix( a.rotate, b.rotate, t ) };
        }

        backdrop_style mix( const backdrop_style& a, const backdrop_style& b, float t ) noexcept
        {
            return { mix( a.blur, b.blur, t ), mix( a.brightness, b.brightness, t ), mix( a.saturation, b.saturation, t ) };
        }

        // 影の並びの間の値。前から順に組にし、足りない方は、ある方を透明にしたものとみなす。
        // 内側と外側の影の組があれば、間の形が無いのですぐに変える(CSS と同じ)
        std::vector<shadow_style> mix( const std::vector<shadow_style>& a, const std::vector<shadow_style>& b, float t )
        {
            const std::size_t both = std::min( a.size(), b.size() );
            for( std::size_t i = 0; i < both; ++i )
            {
                if( a[ i ].inset != b[ i ].inset )
                {
                    return b;
                }
            }
            if( t >= 1.0f )
            {
                return b;
            }
            const auto side = []( const std::vector<shadow_style>& own, const std::vector<shadow_style>& other, std::size_t i ) {
                shadow_style s = i < own.size() ? own[ i ] : other[ i ];
                if( i >= own.size() )
                {
                    s.shadow = s.shadow.with_alpha( 0.0f );
                }
                return s;
            };
            std::vector<shadow_style> out;
            for( std::size_t i = 0; i < std::max( a.size(), b.size() ); ++i )
            {
                const shadow_style from = side( a, b, i );
                shadow_style m = side( b, a, i );
                m.shadow = mix( from.shadow, m.shadow, t );
                m.offset = glm::mix( from.offset, m.offset, t );
                m.blur = glm::mix( from.blur, m.blur, t );
                m.spread = glm::mix( from.spread, m.spread, t );
                out.push_back( m );
            }
            return out;
        }
    }

    bool interpolable( const length& l ) noexcept
    {
        return l.kind == length::unit::pixels || ( l.kind == length::unit::percent && l.low == -length::no_limit && l.high == length::no_limit );
    }

    animated_value read_value( const layout_style& layout, const visual_style& visual, style_property p )
    {
        NE_ASSERT( is_animatable( p ) );
        animated_value out;
        visit_property( layout, visual, p, [ & ]( const auto& field ) { out = field; } );
        return out;
    }

    void write_value( layout_style& layout, visual_style& visual, style_property p, const animated_value& value )
    {
        NE_ASSERT( is_animatable( p ) );
        visit_property( layout, visual, p, [ & ]( auto& field ) { field = std::get<std::remove_cvref_t<decltype( field )>>( value ); } );
    }

    animated_value mix( const animated_value& from, const animated_value& to, float t )
    {
        return std::visit(
            [ & ]( const auto& b ) -> animated_value {
                using T = std::remove_cvref_t<decltype( b )>;
                return mix( std::get<T>( from ), b, t );
            },
            to );
    }
}
