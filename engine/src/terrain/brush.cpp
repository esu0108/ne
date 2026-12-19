#include "ne/terrain/brush.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ne::terrain
{
    namespace
    {
        float smooth01( float t ) noexcept
        {
            t = std::clamp( t, 0.0f, 1.0f );
            return t * t * ( 3.0f - 2.0f * t );
        }

        // ワールドの長方形 [min, max] を含むサンプルの範囲
        sample_rect samples_covering( const height_field& field, glm::vec2 min, glm::vec2 max )
        {
            const glm::vec2 lo = glm::floor( field.to_sample( min ) );
            const glm::vec2 hi = glm::ceil( field.to_sample( max ) ) + 1.0f;
            const auto clamp_x = [ & ]( float v ) { return u32( std::clamp( v, 0.0f, float( field.samples_x() ) ) ); };
            const auto clamp_z = [ & ]( float v ) { return u32( std::clamp( v, 0.0f, float( field.samples_z() ) ) ); };
            return field.clip( { clamp_x( lo.x ), clamp_z( lo.y ), clamp_x( hi.x ), clamp_z( hi.y ) } );
        }
    }

    float brush_weight( const brush& b, float distance ) noexcept
    {
        if( distance >= b.radius || b.radius <= 0.0f )
        {
            return 0.0f;
        }
        const float edge = std::clamp( b.falloff, 0.0f, 1.0f ) * b.radius;
        if( edge <= 0.0f )
        {
            return 1.0f;
        }
        return smooth01( ( b.radius - distance ) / edge );
    }

    sample_rect apply_brush( height_field& field, const brush& b, float delta_time )
    {
        const glm::vec2 center( b.center.x, b.center.z );
        const sample_rect rect = samples_covering( field, center - b.radius, center + b.radius );
        if( rect.empty() || delta_time <= 0.0f )
        {
            return {};
        }

        // ならすときは、書き換える前の値で平均を取る(周り 1 つずつ広げてコピーする)
        std::vector<float> before;
        sample_rect source;
        if( b.mode == brush_mode::smooth )
        {
            source = field.clip( { rect.x0 > 0 ? rect.x0 - 1 : 0, rect.z0 > 0 ? rect.z0 - 1 : 0, rect.x1 + 1, rect.z1 + 1 } );
            before.reserve( std::size_t( source.x1 - source.x0 ) * ( source.z1 - source.z0 ) );
            for( u32 z = source.z0; z < source.z1; ++z )
            {
                for( u32 x = source.x0; x < source.x1; ++x )
                {
                    before.push_back( field.sample( x, z ) );
                }
            }
        }
        const auto old = [ & ]( u32 x, u32 z ) {
            x = std::clamp( x, source.x0, source.x1 - 1 );
            z = std::clamp( z, source.z0, source.z1 - 1 );
            return before[ std::size_t( z - source.z0 ) * ( source.x1 - source.x0 ) + ( x - source.x0 ) ];
        };

        const float rate = std::clamp( b.strength * delta_time, 0.0f, 1.0f );   // flatten・smooth の近づく割合
        field.modify( rect, [ & ]( u32 x, u32 z, float& h ) {
            const glm::vec2 p = field.to_world( glm::vec2( float( x ), float( z ) ) );
            float w = brush_weight( b, glm::length( p - center ) );
            if( w > 0.0f && b.mask )
            {
                w *= std::clamp( b.mask( p ), 0.0f, 1.0f );
            }
            if( w <= 0.0f )
            {
                return;
            }
            switch( b.mode )
            {
            case brush_mode::raise: h += b.strength * delta_time * w; break;
            case brush_mode::lower: h -= b.strength * delta_time * w; break;
            case brush_mode::flatten: h += ( b.target_height - h ) * rate * w; break;
            case brush_mode::smooth:
            {
                float sum = 0.0f;
                for( int dz = -1; dz <= 1; ++dz )
                {
                    for( int dx = -1; dx <= 1; ++dx )
                    {
                        sum += old( u32( std::max( i32( x ) + dx, 0 ) ), u32( std::max( i32( z ) + dz, 0 ) ) );
                    }
                }
                h += ( sum / 9.0f - h ) * rate * w;
                break;
            }
            }
        } );
        return rect;
    }

    sample_rect level_area( height_field& field, glm::vec2 min, glm::vec2 max, float height, float blend )
    {
        blend = std::max( blend, 0.0f );
        const sample_rect rect = samples_covering( field, min - blend, max + blend );
        field.modify( rect, [ & ]( u32 x, u32 z, float& h ) {
            const glm::vec2 p = field.to_world( glm::vec2( float( x ), float( z ) ) );
            // 長方形の外への距離
            const glm::vec2 outside = glm::max( glm::max( min - p, p - max ), glm::vec2( 0.0f ) );
            const float distance = glm::length( outside );
            const float w = blend > 0.0f ? 1.0f - smooth01( distance / blend ) : ( distance <= 0.0f ? 1.0f : 0.0f );
            h += ( height - h ) * w;
        } );
        return rect;
    }
}
