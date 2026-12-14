#include "ne/ui/bezier.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace ne::ui
{
    namespace
    {
        // ガウス・ルジャンドルの 5 点([-1, 1])
        constexpr std::array<float, 5> gauss_x = { 0.0f, -0.5384693101f, 0.5384693101f, -0.9061798459f, 0.9061798459f };
        constexpr std::array<float, 5> gauss_w = { 0.5688888889f, 0.4786286705f, 0.4786286705f, 0.2369268851f, 0.2369268851f };

        template <class Curve>
        float integrate_length( const Curve& c, float t0, float t1 ) noexcept
        {
            const float half = ( t1 - t0 ) * 0.5f;
            const float mid = ( t0 + t1 ) * 0.5f;
            float sum = 0.0f;
            for( std::size_t i = 0; i < gauss_x.size(); ++i )
            {
                sum += gauss_w[ i ] * glm::length( c.derivative( mid + half * gauss_x[ i ] ) );
            }
            return sum * half;
        }

        // 一番近い所: 等しく分けた点で探し、ニュートン法で詰める
        template <class Curve>
        bezier_hit closest( const Curve& c, glm::vec2 p, glm::vec2 ( *second )( const Curve&, float ) ) noexcept
        {
            constexpr int samples = 32;
            float best_t = 0.0f;
            float best = std::numeric_limits<float>::max();
            for( int i = 0; i <= samples; ++i )
            {
                const float t = static_cast<float>( i ) / samples;
                const glm::vec2 d = c.point( t ) - p;
                const float d2 = glm::dot( d, d );
                if( d2 < best )
                {
                    best = d2;
                    best_t = t;
                }
            }
            float t = best_t;
            for( int iteration = 0; iteration < 6; ++iteration )
            {
                const glm::vec2 d = c.point( t ) - p;
                const glm::vec2 first = c.derivative( t );
                const float f = glm::dot( d, first );
                const float df = glm::dot( first, first ) + glm::dot( d, second( c, t ) );
                if( std::abs( df ) < 1e-12f )
                {
                    break;
                }
                t = std::clamp( t - f / df, 0.0f, 1.0f );
            }
            const glm::vec2 point = c.point( t );
            const float refined = glm::distance( point, p );
            if( refined * refined > best )
            {
                return { std::sqrt( best ), best_t, c.point( best_t ) };
            }
            return { refined, t, point };
        }

        glm::vec2 quadratic_second( const quadratic_bezier& c, float ) { return 2.0f * ( c.p0 - 2.0f * c.p1 + c.p2 ); }
        glm::vec2 cubic_second( const cubic_bezier& c, float t )
        {
            return 6.0f * ( ( 1.0f - t ) * ( c.p0 - 2.0f * c.p1 + c.p2 ) + t * ( c.p1 - 2.0f * c.p2 + c.p3 ) );
        }
    }

    glm::vec2 quadratic_bezier::point( float t ) const noexcept
    {
        const float u = 1.0f - t;
        return u * u * p0 + 2.0f * u * t * p1 + t * t * p2;
    }

    glm::vec2 quadratic_bezier::derivative( float t ) const noexcept
    {
        return 2.0f * ( ( 1.0f - t ) * ( p1 - p0 ) + t * ( p2 - p1 ) );
    }

    float quadratic_bezier::length() const noexcept
    {
        return integrate_length( *this, 0.0f, 0.5f ) + integrate_length( *this, 0.5f, 1.0f );
    }

    glm::vec2 cubic_bezier::point( float t ) const noexcept
    {
        const float u = 1.0f - t;
        return u * u * u * p0 + 3.0f * u * u * t * p1 + 3.0f * u * t * t * p2 + t * t * t * p3;
    }

    glm::vec2 cubic_bezier::derivative( float t ) const noexcept
    {
        const float u = 1.0f - t;
        return 3.0f * ( u * u * ( p1 - p0 ) + 2.0f * u * t * ( p2 - p1 ) + t * t * ( p3 - p2 ) );
    }

    glm::vec2 cubic_bezier::tangent( float t ) const noexcept
    {
        glm::vec2 d = derivative( t );
        if( glm::dot( d, d ) < 1e-12f )
        {
            // 端で制御点が重なっている: 2階微分の向き(それも無ければ両端を結ぶ向き)
            d = t < 0.5f ? p2 - p0 : p3 - p1;
            if( glm::dot( d, d ) < 1e-12f )
            {
                d = p3 - p0;
            }
        }
        const float arc_length = glm::length( d );
        return arc_length > 0.0f ? d / arc_length : glm::vec2( 1.0f, 0.0f );
    }

    rect cubic_bezier::bounds() const noexcept
    {
        glm::vec2 lo = glm::min( p0, p3 );
        glm::vec2 hi = glm::max( p0, p3 );
        // 軸ごとに、微分が 0 になる t(2次方程式)
        const glm::vec2 d0 = p1 - p0;
        const glm::vec2 d1 = p2 - p1;
        const glm::vec2 d2 = p3 - p2;
        for( int axis = 0; axis < 2; ++axis )
        {
            const float a = d0[ axis ] - 2.0f * d1[ axis ] + d2[ axis ];
            const float b = 2.0f * ( d1[ axis ] - d0[ axis ] );
            const float c = d0[ axis ];
            float roots[ 2 ];
            int count = 0;
            if( std::abs( a ) < 1e-9f )
            {
                if( std::abs( b ) > 1e-9f )
                {
                    roots[ count++ ] = -c / b;
                }
            }
            else
            {
                const float disc = b * b - 4.0f * a * c;
                if( disc >= 0.0f )
                {
                    const float s = std::sqrt( disc );
                    roots[ count++ ] = ( -b + s ) / ( 2.0f * a );
                    roots[ count++ ] = ( -b - s ) / ( 2.0f * a );
                }
            }
            for( int i = 0; i < count; ++i )
            {
                if( roots[ i ] > 0.0f && roots[ i ] < 1.0f )
                {
                    const float v = point( roots[ i ] )[ axis ];
                    lo[ axis ] = std::min( lo[ axis ], v );
                    hi[ axis ] = std::max( hi[ axis ], v );
                }
            }
        }
        return { lo, hi };
    }

    float cubic_bezier::length() const noexcept
    {
        float sum = 0.0f;
        for( int i = 0; i < 4; ++i )
        {
            sum += integrate_length( *this, static_cast<float>( i ) * 0.25f, static_cast<float>( i + 1 ) * 0.25f );
        }
        return sum;
    }

    cubic_bezier cubic_bezier::part( float t0, float t1 ) const noexcept
    {
        // 開花(blossom)で [t0, t1] の制御点を求める
        const auto blossom = [ & ]( float a, float b, float c ) {
            const auto lerp = []( glm::vec2 x, glm::vec2 y, float t ) { return x + ( y - x ) * t; };
            const glm::vec2 q0 = lerp( p0, p1, a ), q1 = lerp( p1, p2, a ), q2 = lerp( p2, p3, a );
            const glm::vec2 r0 = lerp( q0, q1, b ), r1 = lerp( q1, q2, b );
            return lerp( r0, r1, c );
        };
        return { blossom( t0, t0, t0 ), blossom( t0, t0, t1 ), blossom( t0, t1, t1 ), blossom( t1, t1, t1 ) };
    }

    bezier_hit closest_point( const cubic_bezier& curve, glm::vec2 p ) noexcept
    {
        return closest( curve, p, &cubic_second );
    }

    bezier_hit closest_point( const quadratic_bezier& curve, glm::vec2 p ) noexcept
    {
        return closest( curve, p, &quadratic_second );
    }

    u32 quadratic_count( const cubic_bezier& c, float tolerance, u32 max_count ) noexcept
    {
        // 真ん中の制御点で2次曲線にしたときの誤差は √3 / 36 × |p3 - 3 p2 + 3 p1 - p0|。n 等分すると 1 / n³ になる
        const float error = 0.0481125224f * glm::length( c.p3 - 3.0f * c.p2 + 3.0f * c.p1 - c.p0 );
        const float n = std::ceil( std::cbrt( error / std::max( tolerance, 1e-4f ) ) );
        return static_cast<u32>( std::clamp( n, 1.0f, static_cast<float>( std::max( max_count, 1u ) ) ) );
    }

    void to_quadratics( const cubic_bezier& curve, u32 count, std::span<quadratic_bezier> out ) noexcept
    {
        const u32 n = std::min<u32>( count, static_cast<u32>( out.size() ) );
        for( u32 i = 0; i < n; ++i )
        {
            const cubic_bezier s = curve.part( static_cast<float>( i ) / static_cast<float>( n ), static_cast<float>( i + 1 ) / static_cast<float>( n ) );
            out[ i ] = { s.p0, ( 3.0f * ( s.p1 + s.p2 ) - s.p0 - s.p3 ) * 0.25f, s.p3 };
        }
    }

    void flatten( const cubic_bezier& c, float tolerance, std::vector<glm::vec2>& out )
    {
        // 弦との差は |B''| の最大 / ( 8 n² ) 以下
        const float m = 6.0f * std::max( glm::length( c.p0 - 2.0f * c.p1 + c.p2 ), glm::length( c.p1 - 2.0f * c.p2 + c.p3 ) );
        const float n = std::clamp( std::ceil( std::sqrt( m / ( 8.0f * std::max( tolerance, 1e-4f ) ) ) ), 1.0f, 1024.0f );
        const int segments = static_cast<int>( n );
        for( int i = 0; i <= segments; ++i )
        {
            out.push_back( c.point( static_cast<float>( i ) / n ) );
        }
    }

    cubic_bezier horizontal_wire( glm::vec2 from, glm::vec2 to, float min_reach ) noexcept
    {
        const float reach = std::max( std::abs( to.x - from.x ) * 0.5f, min_reach );
        return { from, from + glm::vec2( reach, 0.0f ), to - glm::vec2( reach, 0.0f ), to };
    }
}
