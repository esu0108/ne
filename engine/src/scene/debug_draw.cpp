#include "ne/scene/debug_draw.h"

#include "ne/scene/camera.h"
#include "ne/scene/hierarchy.h"

#include <entt/entity/registry.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>

namespace ne::scene
{
    namespace
    {
        constexpr u32 circle_segments = 32;

        u32 pack( const glm::vec4& color ) noexcept
        {
            const glm::vec4 c = glm::clamp( color, 0.0f, 1.0f ) * 255.0f + 0.5f;
            return static_cast<u32>( c.r ) | static_cast<u32>( c.g ) << 8 | static_cast<u32>( c.b ) << 16 | static_cast<u32>( c.a ) << 24;
        }

        glm::vec3 transform_point( const glm::mat4& m, const glm::vec3& p ) noexcept
        {
            return glm::vec3( m * glm::vec4( p, 1.0f ) );
        }

        // normal に垂直な2つの単位ベクトル
        void basis( const glm::vec3& normal, glm::vec3& x, glm::vec3& y ) noexcept
        {
            const glm::vec3 n = glm::normalize( normal );
            const glm::vec3 helper = std::abs( n.y ) < 0.99f ? glm::vec3( 0.0f, 1.0f, 0.0f ) : glm::vec3( 1.0f, 0.0f, 0.0f );
            x = glm::normalize( glm::cross( helper, n ) );
            y = glm::cross( n, x );
        }

        glm::mat4 pose_matrix( const transform& t ) noexcept
        {
            glm::mat4 m = glm::mat4_cast( t.rotation );
            m[ 3 ] = glm::vec4( t.position, 1.0f );
            return m;
        }
    }

    std::vector<debug_vertex>& debug_draw::target( const debug_style& style )
    {
        if( style.duration > 0.0f )
        {
            return m_timed.emplace_back( timed_batch{ .remaining = style.duration, .depth_test = style.depth_test } ).vertices;
        }
        return style.depth_test ? m_frame.depth_tested : m_frame.overlay;
    }

    debug_draw::ink debug_draw::ink_of( const debug_style& style ) noexcept
    {
        return { pack( style.color ), std::max( style.width, 0.0f ) };
    }

    void debug_draw::segment( std::vector<debug_vertex>& out, const glm::vec3& a, const glm::vec3& b, ink color )
    {
        out.push_back( { a, color.color, color.width } );
        out.push_back( { b, color.color, color.width } );
    }

    // center + ( cos t * x + sin t * y ) * radius の t = begin〜end を segments 本の線分で
    struct debug_draw::arc_shape
    {
        glm::vec3 center;
        glm::vec3 x;
        glm::vec3 y;
        float radius = 1.0f;
        float begin = 0.0f;
        float end = glm::two_pi<float>();   // 既定は円
        u32 segments = circle_segments;
    };

    void debug_draw::arc( std::vector<debug_vertex>& out, const arc_shape& shape, ink color )
    {
        const auto at = [ & ]( float t ) { return shape.center + ( std::cos( t ) * shape.x + std::sin( t ) * shape.y ) * shape.radius; };
        glm::vec3 previous = at( shape.begin );
        for( u32 i = 1; i <= shape.segments; ++i )
        {
            const glm::vec3 point = at( shape.begin + ( shape.end - shape.begin ) * static_cast<float>( i ) / static_cast<float>( shape.segments ) );
            segment( out, previous, point, color );
            previous = point;
        }
    }

    void debug_draw::line( const glm::vec3& a, const glm::vec3& b, const debug_style& style )
    {
        if( m_enabled )
        {
            segment( target( style ), a, b, ink_of( style ) );
        }
    }

    void debug_draw::arrow( const glm::vec3& from, const glm::vec3& to, const debug_style& style )
    {
        const float length = glm::length( to - from );
        if( !m_enabled || length <= 0.0f )
        {
            return;
        }
        std::vector<debug_vertex>& out = target( style );
        const ink color = ink_of( style );
        segment( out, from, to, color );
        const glm::vec3 direction = ( to - from ) / length;
        glm::vec3 x, y;
        basis( direction, x, y );
        const float head = std::min( length * 0.2f, 0.3f );
        const glm::vec3 back = to - direction * head;
        for( const glm::vec3& side : { x, -x, y, -y } )
        {
            segment( out, to, back + side * head * 0.4f, color );
        }
    }

    void debug_draw::axes( const glm::mat4& world, float length, const debug_style& style )
    {
        if( !m_enabled )
        {
            return;
        }
        std::vector<debug_vertex>& out = target( style );
        const glm::vec3 origin( world[ 3 ] );
        const glm::vec4 colors[] = { debug_color::red, debug_color::green, debug_color::blue };
        for( int axis = 0; axis < 3; ++axis )
        {
            const glm::vec3 direction = glm::normalize( glm::vec3( world[ axis ] ) );
            segment( out, origin, origin + direction * length, { pack( colors[ axis ] ), ink_of( style ).width } );
        }
    }

    void debug_draw::box( const glm::mat4& world, const glm::vec3& half_extents, const debug_style& style )
    {
        if( !m_enabled )
        {
            return;
        }
        std::vector<debug_vertex>& out = target( style );
        const ink color = ink_of( style );
        glm::vec3 corners[ 8 ];
        for( int i = 0; i < 8; ++i )
        {
            const glm::vec3 sign( i & 1 ? 1.0f : -1.0f, i & 2 ? 1.0f : -1.0f, i & 4 ? 1.0f : -1.0f );
            corners[ i ] = transform_point( world, sign * half_extents );
        }
        for( int i = 0; i < 8; ++i )
        {
            for( int bit = 1; bit < 8; bit <<= 1 )
            {
                if( ( i & bit ) == 0 )
                {
                    segment( out, corners[ i ], corners[ i | bit ], color );   // 1 つの軸だけが違う角を結ぶ(12 本)
                }
            }
        }
    }

    void debug_draw::circle( const glm::vec3& center, const glm::vec3& normal, float radius, const debug_style& style )
    {
        if( !m_enabled )
        {
            return;
        }
        glm::vec3 x, y;
        basis( normal, x, y );
        arc( target( style ), { center, x, y, radius }, ink_of( style ) );
    }

    void debug_draw::ellipse( const glm::vec3& center, const glm::vec3& axis_x, const glm::vec3& axis_y, const debug_style& style )
    {
        if( m_enabled )
        {
            arc( target( style ), { center, axis_x, axis_y, 1.0f }, ink_of( style ) );
        }
    }

    void debug_draw::sphere( const glm::vec3& center, float radius, const debug_style& style )
    {
        if( !m_enabled )
        {
            return;
        }
        std::vector<debug_vertex>& out = target( style );
        const ink color = ink_of( style );
        const glm::vec3 x( 1.0f, 0.0f, 0.0f ), y( 0.0f, 1.0f, 0.0f ), z( 0.0f, 0.0f, 1.0f );
        arc( out, { center, x, y, radius }, color );
        arc( out, { center, y, z, radius }, color );
        arc( out, { center, z, x, radius }, color );
    }

    void debug_draw::capsule( const glm::mat4& world, float half_height, float radius, const debug_style& style )
    {
        if( !m_enabled )
        {
            return;
        }
        std::vector<debug_vertex>& out = target( style );
        const ink color = ink_of( style );
        const glm::vec3 x = glm::vec3( world[ 0 ] ), y = glm::vec3( world[ 1 ] ), z = glm::vec3( world[ 2 ] );
        const glm::vec3 center( world[ 3 ] );
        const glm::vec3 top = center + y * half_height, bottom = center - y * half_height;
        constexpr float pi = glm::pi<float>();
        arc( out, { top, x, z, radius }, color );
        arc( out, { bottom, x, z, radius }, color );
        arc( out, { top, x, y, radius, 0.0f, pi, circle_segments / 2 }, color );   // 上の半球
        arc( out, { top, z, y, radius, 0.0f, pi, circle_segments / 2 }, color );
        arc( out, { bottom, x, y, radius, pi, 2.0f * pi, circle_segments / 2 }, color );   // 下の半球
        arc( out, { bottom, z, y, radius, pi, 2.0f * pi, circle_segments / 2 }, color );
        for( const glm::vec3& side : { x, -x, z, -z } )
        {
            segment( out, top + side * radius, bottom + side * radius, color );
        }
    }

    void debug_draw::cone( const glm::mat4& world, float length, float angle, const debug_style& style )
    {
        if( !m_enabled )
        {
            return;
        }
        std::vector<debug_vertex>& out = target( style );
        const ink color = ink_of( style );
        const glm::vec3 apex( world[ 3 ] );
        const glm::vec3 forward = -glm::normalize( glm::vec3( world[ 2 ] ) );
        const glm::vec3 x = glm::normalize( glm::vec3( world[ 0 ] ) ), y = glm::normalize( glm::vec3( world[ 1 ] ) );
        const glm::vec3 base = apex + forward * ( length * std::cos( angle ) );
        const float radius = length * std::sin( angle );
        arc( out, { base, x, y, radius }, color );
        for( const glm::vec3& side : { x, -x, y, -y } )
        {
            segment( out, apex, base + side * radius, color );
        }
    }

    void debug_draw::frustum( const glm::mat4& world, float vertical_fov, float aspect, float near_plane, float far_plane,
                              const debug_style& style )
    {
        if( !m_enabled )
        {
            return;
        }
        std::vector<debug_vertex>& out = target( style );
        const ink color = ink_of( style );
        const float tan_half = std::tan( vertical_fov * 0.5f );
        glm::vec3 corners[ 2 ][ 4 ];
        const float distances[] = { near_plane, far_plane };
        for( int plane = 0; plane < 2; ++plane )
        {
            const float d = distances[ plane ];
            const float h = tan_half * d, w = h * aspect;
            const glm::vec3 local[] = { { -w, -h, -d }, { w, -h, -d }, { w, h, -d }, { -w, h, -d } };
            for( int i = 0; i < 4; ++i )
            {
                corners[ plane ][ i ] = transform_point( world, local[ i ] );
            }
        }
        for( int i = 0; i < 4; ++i )
        {
            segment( out, corners[ 0 ][ i ], corners[ 0 ][ ( i + 1 ) % 4 ], color );
            segment( out, corners[ 1 ][ i ], corners[ 1 ][ ( i + 1 ) % 4 ], color );
            segment( out, corners[ 0 ][ i ], corners[ 1 ][ i ], color );
        }
    }

    void debug_draw::grid( const glm::vec3& center, u32 cells, float spacing, const debug_style& style )
    {
        if( !m_enabled || cells == 0 )
        {
            return;
        }
        std::vector<debug_vertex>& out = target( style );
        const ink color = ink_of( style );
        const float half = static_cast<float>( cells ) * spacing * 0.5f;
        for( u32 i = 0; i <= cells; ++i )
        {
            const float t = -half + static_cast<float>( i ) * spacing;
            segment( out, center + glm::vec3( t, 0.0f, -half ), center + glm::vec3( t, 0.0f, half ), color );
            segment( out, center + glm::vec3( -half, 0.0f, t ), center + glm::vec3( half, 0.0f, t ), color );
        }
    }

    debug_lines debug_draw::take( float delta_time )
    {
        debug_lines lines = std::move( m_frame );
        m_frame = {};
        for( const timed_batch& batch : m_timed )
        {
            std::vector<debug_vertex>& out = batch.depth_test ? lines.depth_tested : lines.overlay;
            out.insert( out.end(), batch.vertices.begin(), batch.vertices.end() );
        }
        for( timed_batch& batch : m_timed )
        {
            batch.remaining -= delta_time;
        }
        std::erase_if( m_timed, []( const timed_batch& batch ) { return batch.remaining <= 0.0f; } );
        return lines;
    }

    void debug_draw::clear()
    {
        m_frame = {};
        m_timed.clear();
    }

    // ---------------------------------------------------------------------------

    void draw_lights( const entt::registry& registry, debug_draw& debug, const debug_style& style )
    {
        for( const entt::entity e : registry.view<point_light, transform>() )
        {
            debug.sphere( glm::vec3( world_matrix( registry, e )[ 3 ] ), registry.get<point_light>( e ).range, style );
        }
        for( const entt::entity e : registry.view<spot_light, transform>() )
        {
            const spot_light& light = registry.get<spot_light>( e );
            debug.cone( pose_matrix( world_pose( registry, e ) ), light.range, light.outer_angle, style );
        }
    }

    void draw_cameras( const entt::registry& registry, debug_draw& debug, float aspect, float far_plane, entt::entity skip,
                       const debug_style& style )
    {
        for( const entt::entity e : registry.view<camera, transform>() )
        {
            if( e == skip )
            {
                continue;
            }
            const camera& lens = registry.get<camera>( e );
            debug.frustum( pose_matrix( world_pose( registry, e ) ), lens.vertical_fov, aspect, lens.near_plane, far_plane, style );
        }
    }
}
