#include "ne/ui/world_panel.h"

#include "ne/scene/components.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace ne::ui
{
    world_camera world_camera::from( const glm::mat4& view_matrix, const glm::mat4& projection_matrix, glm::vec2 viewport_size, float pixel_scale )
    {
        world_camera c;
        c.view = view_matrix;
        c.projection = projection_matrix;
        c.view_projection = projection_matrix * view_matrix;
        c.inverse_view_projection = glm::inverse( c.view_projection );
        const glm::mat4 inverse_view = glm::inverse( view_matrix );
        c.position = glm::vec3( inverse_view[ 3 ] );
        c.right = glm::normalize( glm::vec3( inverse_view[ 0 ] ) );
        c.up = glm::normalize( glm::vec3( inverse_view[ 1 ] ) );
        c.forward = -glm::normalize( glm::vec3( inverse_view[ 2 ] ) );
        c.viewport = glm::max( viewport_size, glm::vec2( 1.0f ) );
        c.scale = pixel_scale > 0.0f ? pixel_scale : 1.0f;
        return c;
    }

    ray world_camera::ray_at( glm::vec2 pixel ) const noexcept
    {
        const glm::vec2 ndc( pixel.x / viewport.x * 2.0f - 1.0f, 1.0f - pixel.y / viewport.y * 2.0f );
        // reversed-Z: 近平面が 1。遠方無限なので 0 は無限遠になる(w = 0)。近平面と 0.5 の点を結ぶ
        const glm::vec4 near_point = inverse_view_projection * glm::vec4( ndc, 1.0f, 1.0f );
        const glm::vec4 far_point = inverse_view_projection * glm::vec4( ndc, 0.5f, 1.0f );
        const glm::vec3 a = glm::vec3( near_point ) / near_point.w;
        const glm::vec3 b = glm::vec3( far_point ) / far_point.w;
        const glm::vec3 d = b - a;
        const float length = glm::length( d );
        return { .origin = a, .direction = length > 0.0f ? d / length : forward };
    }

    std::optional<glm::vec2> world_camera::to_screen( glm::vec3 point ) const noexcept
    {
        const glm::vec4 clip = view_projection * glm::vec4( point, 1.0f );
        if( clip.w <= 1e-6f || clip.z > clip.w )
        {
            return std::nullopt;   // カメラの後ろか、近平面より手前(reversed-Z なので z > w)
        }
        const glm::vec2 ndc = glm::vec2( clip ) / clip.w;
        return glm::vec2( ( ndc.x + 1.0f ) * 0.5f * viewport.x, ( 1.0f - ndc.y ) * 0.5f * viewport.y );
    }

    float world_camera::pixel_size_at( float depth ) const noexcept
    {
        const float focal = std::abs( projection[ 1 ][ 1 ] );   // 1 / tan( 縦の画角 / 2 )
        return 2.0f * std::max( depth, 1e-4f ) / ( std::max( focal, 1e-6f ) * viewport.y );
    }

    panel_placement place_panel( const world_panel& panel, const scene::transform& transform, const world_camera& camera )
    {
        panel_placement p;
        p.scale = panel.sizing == panel_sizing::screen ? camera.scale : std::max( panel.resolution, 1e-3f );
        p.size = glm::max( panel.size, glm::vec2( 0.0f ) ) * p.scale;
        p.distance = glm::length( transform.position - camera.position );

        // 板の 1 ピクセル(document の物理ピクセル)のメートル
        float meters = 0.0f;
        if( panel.sizing == panel_sizing::screen )
        {
            meters = camera.pixel_size_at( glm::dot( transform.position - camera.position, camera.forward ) );   // 画面の 1 物理ピクセル
        }
        else
        {
            meters = panel.pixel_size / p.scale;
        }

        glm::vec3 right, up, normal;
        if( panel.facing == panel_facing::billboard )
        {
            right = camera.right;
            up = camera.up;
            normal = -camera.forward;
        }
        else
        {
            const glm::mat3 r = glm::mat3_cast( transform.rotation );
            right = r[ 0 ];
            up = r[ 1 ];
            normal = r[ 2 ];
        }
        // 板の x は右、y は下(document の座標)
        const glm::vec3 x = right * meters;
        const glm::vec3 y = -up * meters;
        const glm::vec3 origin = transform.position - x * ( panel.pivot.x * p.size.x ) - y * ( panel.pivot.y * p.size.y );
        p.world = glm::mat4( glm::vec4( x, 0.0f ), glm::vec4( y, 0.0f ), glm::vec4( normal, 0.0f ), glm::vec4( origin, 1.0f ) );
        return p;
    }

    bool panel_in_view( const panel_placement& placement, const world_camera& camera ) noexcept
    {
        const glm::mat4 to_clip = camera.view_projection * placement.world;
        const glm::vec2 corners[] = { { 0.0f, 0.0f }, { placement.size.x, 0.0f }, { placement.size.x, placement.size.y }, { 0.0f, placement.size.y } };
        glm::vec4 clip[ 4 ];
        for( int i = 0; i < 4; ++i )
        {
            clip[ i ] = to_clip * glm::vec4( corners[ i ], 0.0f, 1.0f );
        }
        const auto all = [ & ]( auto&& outside ) { return std::all_of( std::begin( clip ), std::end( clip ), outside ); };
        return !( all( []( const glm::vec4& c ) { return c.x < -c.w; } ) || all( []( const glm::vec4& c ) { return c.x > c.w; } ) ||
                  all( []( const glm::vec4& c ) { return c.y < -c.w; } ) || all( []( const glm::vec4& c ) { return c.y > c.w; } ) ||
                  all( []( const glm::vec4& c ) { return c.z > c.w; } ) );   // reversed-Z: 近平面の手前は z > w
    }

    std::optional<panel_hit> intersect_panel( const panel_placement& placement, const ray& r ) noexcept
    {
        // 板の座標(x, y はピクセル、z は板の法線の向き)で交わりを求める
        const glm::mat4 inverse = glm::inverse( placement.world );
        const glm::vec3 o = glm::vec3( inverse * glm::vec4( r.origin, 1.0f ) );
        const glm::vec3 d = glm::vec3( inverse * glm::vec4( r.direction, 0.0f ) );
        if( std::abs( d.z ) < 1e-9f )
        {
            return std::nullopt;   // 平面と平行
        }
        const float t = -o.z / d.z;   // r.direction は長さ 1 なので、t はメートル
        if( !( t >= 0.0f ) )
        {
            return std::nullopt;
        }
        panel_hit hit;
        hit.point = glm::vec2( o ) + glm::vec2( d ) * t;
        hit.distance = t;
        hit.inside = hit.point.x >= 0.0f && hit.point.y >= 0.0f && hit.point.x <= placement.size.x && hit.point.y <= placement.size.y;
        return hit;
    }
}
