#include "ne/render/shadow_cascades.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace ne::render
{
    shadow_cascade_set compute_shadow_cascades( const glm::mat4& view, const glm::mat4& projection,
                                                const glm::vec3& light_direction, const shadow_settings& settings )
    {
        shadow_cascade_set out;
        out.count = std::clamp( settings.cascade_count, 1u, max_shadow_cascades );

        // perspective_reversed_z: m[0][0] = f / aspect、m[1][1] = f、m[3][2] = near
        const float near_plane = projection[ 3 ][ 2 ];
        const float tan_x = 1.0f / projection[ 0 ][ 0 ];
        const float tan_y = 1.0f / projection[ 1 ][ 1 ];
        const float far_plane = std::max( settings.distance, near_plane * 2.0f );
        const glm::mat4 camera_to_world = glm::inverse( view );

        const glm::vec3 direction = glm::normalize( light_direction );
        const glm::vec3 up = std::abs( direction.y ) > 0.99f ? glm::vec3( 0.0f, 0.0f, 1.0f ) : glm::vec3( 0.0f, 1.0f, 0.0f );
        const float resolution = static_cast<float>( std::max( settings.resolution, 1u ) );

        // 影を受ける所の横の 4 つの面(画面の左右・下上)と、カメラの前方向(receivers)
        const math::frustum screen = math::extract_frustum( projection * view );
        const glm::vec3 eye( camera_to_world[ 3 ] );
        const glm::vec3 forward = -glm::normalize( glm::vec3( camera_to_world[ 2 ] ) );

        float split_near = near_plane;
        float receive_near = 0.0f;   // このカスケードを読み始める距離(前のカスケードの終わりの混ぜる幅から)
        for( u32 i = 0; i < out.count; ++i )
        {
            const float t = static_cast<float>( i + 1 ) / static_cast<float>( out.count );
            const float logarithmic = near_plane * std::pow( far_plane / near_plane, t );
            const float linear = near_plane + ( far_plane - near_plane ) * t;
            const float split_far = i + 1 == out.count ? far_plane
                                                          : settings.split_lambda * logarithmic + ( 1.0f - settings.split_lambda ) * linear;

            // 区間の8つの角(カメラ空間は -Z が前)→ ワールド
            std::array<glm::vec3, 8> corners;
            u32 k = 0;
            for( const float d : { split_near, split_far } )
            {
                for( const float sy : { -1.0f, 1.0f } )
                {
                    for( const float sx : { -1.0f, 1.0f } )
                    {
                        corners[ k++ ] = glm::vec3( camera_to_world * glm::vec4( sx * d * tan_x, sy * d * tan_y, -d, 1.0f ) );
                    }
                }
            }
            glm::vec3 center( 0.0f );
            for( const glm::vec3& c : corners )
            {
                center += c;
            }
            center /= 8.0f;
            float radius = 0.0f;
            for( const glm::vec3& c : corners )
            {
                radius = std::max( radius, glm::length( c - center ) );
            }
            radius = std::ceil( radius * 16.0f ) / 16.0f;   // 浮動小数の揺れで大きさが変わらないように丸める

            // 光源の視点(境界球の手前 radius から中心を見る)と、reversed-Z の正射影(深度: 光源側が 1)
            const glm::mat4 light_view = glm::lookAt( center - direction * radius, center, up );
            glm::mat4 light_projection( 0.0f );
            light_projection[ 0 ][ 0 ] = 1.0f / radius;
            light_projection[ 1 ][ 1 ] = 1.0f / radius;
            light_projection[ 2 ][ 2 ] = 1.0f / ( 2.0f * radius );   // 光源の視点の z ∈ [-2r, 0] → 深度 [0, 1]
            light_projection[ 3 ][ 2 ] = 1.0f;
            light_projection[ 3 ][ 3 ] = 1.0f;

            // テクセル単位のスナップ: ワールドの原点がテクセルの格子に乗るように xy をずらす
            const glm::vec4 origin = light_projection * light_view * glm::vec4( 0.0f, 0.0f, 0.0f, 1.0f );
            const glm::vec2 texel = glm::vec2( origin ) * ( resolution * 0.5f );
            const glm::vec2 offset = ( glm::round( texel ) - texel ) * ( 2.0f / resolution );
            light_projection[ 3 ][ 0 ] += offset.x;
            light_projection[ 3 ][ 1 ] += offset.y;

            shadow_cascade& cascade = out.cascades[ i ];
            cascade.view_projection = light_projection * light_view;
            cascade.split_near = split_near;
            cascade.split_far = split_far;
            cascade.radius = radius;
            cascade.texel_size = 2.0f * radius / resolution;
            // 影を読む位置は、法線の向きに normal_offset テクセルと、まわりを混ぜて読む幅(約 3 テクセル)だけ外へずれうる
            const float margin = ( std::max( settings.normal_offset, 0.0f ) + 3.0f ) * cascade.texel_size;
            const std::array<glm::vec4, 6> faces = { screen.planes[ 0 ], screen.planes[ 1 ], screen.planes[ 2 ], screen.planes[ 3 ],
                                                     glm::vec4( forward, -glm::dot( forward, eye ) - receive_near ),
                                                     glm::vec4( -forward, glm::dot( forward, eye ) + split_far ) };
            for( std::size_t f = 0; f < faces.size(); ++f )
            {
                if( glm::dot( glm::vec3( faces[ f ] ), direction ) <= 0.0f )   // 光が面の内側へ向かうなら、外の物の影も入りうる
                {
                    cascade.receivers[ f ] = faces[ f ] + glm::vec4( 0.0f, 0.0f, 0.0f, margin );
                }
            }
            receive_near = split_far - ( split_far - split_near ) * std::clamp( settings.blend_ratio, 0.0f, 1.0f );
            split_near = split_far;
        }
        return out;
    }

    shader::shadow_cascades to_gpu( const shadow_cascade_set& set, const shadow_settings& settings )
    {
        shader::shadow_cascades gpu = {};
        gpu.header = {
            .count = set.count,
            .blend_ratio = settings.blend_ratio,
            .normal_offset = settings.normal_offset,
            .distance = set.count > 0 ? set.cascades[ set.count - 1 ].split_far : 0.0f,
        };
        for( u32 i = 0; i < set.count; ++i )
        {
            const shadow_cascade& c = set.cascades[ i ];
            gpu.cascades[ i ] = {
                .view_projection = c.view_projection,
                .split_far = c.split_far,
                .texel_size = c.texel_size,
                .split_near = c.split_near,
                .padding = 0.0f,
            };
        }
        return gpu;
    }
}
