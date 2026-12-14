#include "editor_camera.h"

#include "ne/core/math.h"

#include <algorithm>
#include <cmath>

namespace ne::editor
{
    namespace
    {
        const float max_pitch = glm::radians( 89.0f );
    }

    editor_camera editor_camera::looking_at( const glm::vec3& eye, const glm::vec3& target, editor_camera_options options )
    {
        editor_camera camera( options );
        const glm::vec3 offset = target - eye;
        const float length = glm::length( offset );
        const glm::vec3 direction = length > 1e-5f ? offset / length : glm::vec3( 0.0f, 0.0f, -1.0f );
        camera.m_position = eye;
        camera.m_yaw = std::atan2( -direction.x, -direction.z );
        camera.m_pitch = std::clamp( std::asin( std::clamp( direction.y, -1.0f, 1.0f ) ), -max_pitch, max_pitch );
        camera.m_distance = camera.m_target_distance = std::max( length, options.min_distance );
        return camera;
    }

    glm::quat editor_camera::rotation() const noexcept
    {
        return glm::angleAxis( m_yaw, glm::vec3( 0.0f, 1.0f, 0.0f ) ) * glm::angleAxis( m_pitch, glm::vec3( 1.0f, 0.0f, 0.0f ) );
    }

    void editor_camera::focus_on( const glm::vec3& center, float away ) noexcept
    {
        m_distance = m_target_distance = std::max( away, m_options.min_distance );
        m_position = center - forward() * m_distance;
    }

    bool editor_camera::update( const platform::input_state& input, float delta_time, float pixel_size, bool orbit_allowed )
    {
        using platform::key;
        using platform::mouse_button;
        m_since_speed += delta_time;
        const glm::vec2 delta = input.mouse_delta;
        bool moved = false;

        if( input.down( mouse_button::right ) )
        {
            // 見回して飛ぶ(注視点は正面の同じ距離へ動く)。ホイールで寄る途中ならその場でやめる
            m_target_distance = m_distance;
            if( input.wheel != 0.0f )
            {
                m_speed = std::clamp( m_speed * std::pow( m_options.speed_step, input.wheel ), m_options.min_speed, m_options.max_speed );
                m_since_speed = 0.0f;
            }
            if( delta != glm::vec2( 0.0f ) )
            {
                m_yaw -= delta.x * m_options.look_sensitivity;
                m_pitch = std::clamp( m_pitch - delta.y * m_options.look_sensitivity, -max_pitch, max_pitch );
                moved = true;
            }
            const auto axis = [ & ]( key positive, key negative ) {
                return ( input.down( positive ) ? 1.0f : 0.0f ) - ( input.down( negative ) ? 1.0f : 0.0f );
            };
            const glm::vec3 local( axis( key::d, key::a ), axis( key::e, key::q ), axis( key::s, key::w ) );
            if( local != glm::vec3( 0.0f ) )
            {
                glm::vec3 move = rotation() * glm::vec3( local.x, 0.0f, local.z ) + glm::vec3( 0.0f, local.y, 0.0f );
                if( glm::dot( move, move ) > 1.0f )
                {
                    move = glm::normalize( move );   // 斜めに速くならない
                }
                const float velocity = m_speed * ( input.down( key::shift ) ? m_options.fast_multiplier : 1.0f );
                m_position += move * ( velocity * delta_time );
                moved = true;
            }
            return moved;
        }

        if( orbit_allowed && input.down( key::alt ) && input.down( mouse_button::left ) && delta != glm::vec2( 0.0f ) )
        {
            // 注視点の周りを回る
            const glm::vec3 center = pivot();
            m_yaw -= delta.x * m_options.look_sensitivity;
            m_pitch = std::clamp( m_pitch - delta.y * m_options.look_sensitivity, -max_pitch, max_pitch );
            m_position = center - forward() * m_distance;
            moved = true;
        }
        else if( input.down( mouse_button::middle ) && delta != glm::vec2( 0.0f ) )
        {
            // 平行移動(カーソルと同じ向きにシーンが動く = カメラは逆へ)
            const glm::quat r = rotation();
            const glm::vec3 right = r * glm::vec3( 1.0f, 0.0f, 0.0f );
            const glm::vec3 up = r * glm::vec3( 0.0f, 1.0f, 0.0f );
            m_position += ( -right * delta.x + up * delta.y ) * pixel_size;
            moved = true;
        }
        if( input.wheel != 0.0f )
        {
            // 注視点へ寄る・離れる(目標の距離を変える。途中なら掛け足す)
            m_target_distance = std::max( m_target_distance * std::pow( 1.0f - m_options.dolly_step, input.wheel ), m_options.min_distance );
            moved = true;
        }
        advance_dolly( delta_time );
        return moved;
    }

    // 距離を目標へ近づける(対数で。注視点は動かさない)
    void editor_camera::advance_dolly( float delta_time ) noexcept
    {
        if( !animating() )
        {
            return;
        }
        const glm::vec3 center = pivot();
        m_distance = math::damp_log( m_distance, m_target_distance, delta_time, m_options.dolly_time );
        if( std::abs( m_distance - m_target_distance ) <= m_target_distance * 1e-3f )
        {
            m_distance = m_target_distance;
        }
        m_position = center - forward() * m_distance;
    }
}
