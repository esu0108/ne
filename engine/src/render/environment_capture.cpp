#include "ne/render/environment_capture.h"

#include "ne/interop/sampling.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace ne::render
{
    namespace
    {
        namespace sampling = shader::sampling;

        glm::vec3 ne_direction( u32 face, float s, float t ) noexcept
        {
            const glm::vec3 c = sampling::cube_face_direction( face, s, t );
            return { c.x, c.y, -c.z };
        }

        // 面の位置 (s, t) の双線形(画素の中心で。端の画素で止める)
        glm::vec3 sample_face( const environment_capture_face& face, float s, float t ) noexcept
        {
            if( face.width == 0 || face.height == 0 || face.radiance.size() < std::size_t{ face.width } * face.height )
            {
                return glm::vec3( 0.0f );
            }
            const float x = ( s * 0.5f + 0.5f ) * static_cast<float>( face.width ) - 0.5f;
            const float y = ( t * 0.5f + 0.5f ) * static_cast<float>( face.height ) - 0.5f;
            const float fx = std::floor( x );
            const float fy = std::floor( y );
            const int x0 = std::clamp( static_cast<int>( fx ), 0, static_cast<int>( face.width ) - 1 );
            const int x1 = std::clamp( static_cast<int>( fx ) + 1, 0, static_cast<int>( face.width ) - 1 );
            const int y0 = std::clamp( static_cast<int>( fy ), 0, static_cast<int>( face.height ) - 1 );
            const int y1 = std::clamp( static_cast<int>( fy ) + 1, 0, static_cast<int>( face.height ) - 1 );
            const auto at = [ & ]( int px, int py ) {
                return face.radiance[ static_cast<std::size_t>( py ) * face.width + static_cast<std::size_t>( px ) ];
            };
            const float ax = x - fx;
            const float ay = y - fy;
            return glm::mix( glm::mix( at( x0, y0 ), at( x1, y0 ), ax ), glm::mix( at( x0, y1 ), at( x1, y1 ), ax ), ay );
        }
    }

    glm::mat4 cube_face_view( u32 face, const glm::vec3& position ) noexcept
    {
        const glm::vec3 forward = glm::normalize( ne_direction( face, 0.0f, 0.0f ) );
        const glm::vec3 up = ne_direction( face, 0.0f, -1.0f ) - ne_direction( face, 0.0f, 0.0f );   // 面の上の端(t = −1)の向き
        return glm::lookAt( position, position + forward, glm::normalize( up ) );
    }

    environment_panorama cube_to_panorama( std::span<const environment_capture_face, cube_face_count> faces, u32 width, u32 height )
    {
        environment_panorama panorama{ width, height, {} };
        panorama.radiance.resize( std::size_t{ width } * height );
        for( u32 y = 0; y < height; ++y )
        {
            for( u32 x = 0; x < width; ++x )
            {
                const glm::vec2 uv( ( static_cast<float>( x ) + 0.5f ) / static_cast<float>( width ),
                                    ( static_cast<float>( y ) + 0.5f ) / static_cast<float>( height ) );
                const sampling::cube_coordinate at = sampling::cube_coordinate_of( sampling::panorama_direction( uv ) );
                panorama.radiance[ std::size_t{ y } * width + x ] = sample_face( faces[ at.face ], at.s, at.t );
            }
        }
        return panorama;
    }
}
