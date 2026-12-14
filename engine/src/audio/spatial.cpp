#include "ne/audio/spatial.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace ne::audio
{
    float attenuation( float distance, const spatial_desc& desc ) noexcept
    {
        const float inner = std::max( desc.min_distance, 1e-3f );
        if( desc.curve == rolloff::none || distance <= inner )
        {
            return 1.0f;
        }
        const float outer = std::max( desc.max_distance, inner );
        if( distance >= outer )
        {
            return 0.0f;
        }
        if( desc.curve == rolloff::linear )
        {
            return 1.0f - ( distance - inner ) / ( outer - inner );
        }
        // inverse: inner / distance を、outer で 0 になるように引いて伸ばす
        const float at_far = inner / outer;
        return ( inner / distance - at_far ) / ( 1.0f - at_far );
    }

    stereo_gains pan_gains( float pan ) noexcept
    {
        const float angle = ( std::clamp( pan, -1.0f, 1.0f ) + 1.0f ) * ( std::numbers::pi_v<float> * 0.25f );
        return { std::cos( angle ), std::sin( angle ) };
    }

    float doppler_ratio( const glm::vec3& to_source, const glm::vec3& source_velocity, const glm::vec3& listener_velocity,
                         float factor ) noexcept
    {
        if( factor <= 0.0f )
        {
            return 1.0f;
        }
        constexpr float limit = speed_of_sound * 0.5f;
        const float listener_toward = std::clamp( glm::dot( listener_velocity, to_source ) * factor, -limit, limit );   // 近づくと高い
        const float source_away = std::clamp( glm::dot( source_velocity, to_source ) * factor, -limit, limit );         // 離れると低い
        return ( speed_of_sound + listener_toward ) / ( speed_of_sound + source_away );
    }

    spatial_result spatialize( const listener_pose& listener, const glm::vec3& source_position, const glm::vec3& source_velocity,
                               const spatial_desc& desc ) noexcept
    {
        const glm::vec3 offset = source_position - listener.position;
        const float distance = glm::length( offset );
        spatial_result out;
        out.gain = attenuation( distance, desc );
        if( distance < 1e-4f )
        {
            return out;   // リスナーの位置: 中央、ドップラー無し
        }
        const glm::vec3 to_source = offset / distance;
        const glm::vec3 right = listener.rotation * glm::vec3( 1.0f, 0.0f, 0.0f );
        // min_distance より近いと中央へ寄せる(音源がリスナーを通り抜けるときに左右が跳ばないように)
        const float inner = std::max( desc.min_distance, 1e-3f );
        out.pan = glm::dot( to_source, right ) * std::min( distance / inner, 1.0f );
        out.pitch = doppler_ratio( to_source, source_velocity, listener.velocity, desc.doppler );
        return out;
    }
}
