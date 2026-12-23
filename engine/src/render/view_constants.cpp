#include "ne/render/view_constants.h"

#include <algorithm>
#include <cmath>

namespace ne::render
{
    shader::view_constants make_view_constants( const render_view& view ) noexcept
    {
        const render_camera& camera = view.camera;
        const glm::mat4 inverse_view = glm::inverse( camera.view );
        const glm::mat4 inverse_view_projection = glm::inverse( camera.view_projection );
        const glm::mat4 inverse_unjittered_view_projection = glm::inverse( camera.unjittered_view_projection );
        const glm::mat4& previous = view.previous_camera.unjittered_view_projection;
        const float height = static_cast<float>( std::max( view.height, 1u ) );

        shader::view_constants constants = {};
        constants.view = camera.view;
        constants.view_projection = camera.view_projection;
        constants.inverse_view_projection = inverse_view_projection;
        constants.unjittered_view_projection = camera.unjittered_view_projection;
        constants.inverse_unjittered_view_projection = inverse_unjittered_view_projection;
        constants.previous_view_projection = previous;
        constants.reproject = previous * inverse_view_projection;
        constants.unjittered_reproject = previous * inverse_unjittered_view_projection;
        constants.camera_position = camera.position;
        constants.near_plane = camera.near_plane();
        constants.camera_forward = camera.forward();
        constants.frame_index = static_cast<u32>( view.frame_index );
        constants.camera_right = glm::vec3( inverse_view[ 0 ] );
        constants.pixel_spread = 2.0f * std::tan( camera.vertical_fov() * 0.5f ) / height;
        constants.camera_up = glm::vec3( inverse_view[ 1 ] );
        constants.time = view.time;
        constants.viewport_size = glm::vec2( static_cast<float>( view.width ), static_cast<float>( view.height ) );
        constants.jitter = camera.jitter;
        constants.projection_scale = glm::vec2( camera.unjittered_projection[ 0 ][ 0 ], camera.unjittered_projection[ 1 ][ 1 ] );
        constants.delta_time = view.delta_time;
        // ピクセルへの向き: ビュー空間の近い面(reversed-Z の深度 1)の点を、前方向の成分を 1 にして、カメラの回転だけで回す。
        // NDC について 1 次なので、3 点から中心と傾きを求める。ワールドの点からカメラの位置を引いてはいけない: 近い面はカメラの
        // すぐ前なので、原点から数 km 離れると float の刻みで 1 ピクセル以上ずれ、カメラがわずかに動くたびにずれ方が変わる(像が揺れる)
        const glm::mat4 inverse_projection = glm::inverse( camera.projection );
        const auto ray = [ & ]( float x, float y ) {
            const glm::vec4 p = inverse_projection * glm::vec4( x, y, 1.0f, 1.0f );
            return glm::mat3( inverse_view ) * ( glm::vec3( p ) / -p.z );
        };
        constants.ray_center = ray( 0.0f, 0.0f );
        constants.ray_right = ray( 1.0f, 0.0f ) - constants.ray_center;
        constants.ray_up = ray( 0.0f, 1.0f ) - constants.ray_center;
        return constants;
    }
}
