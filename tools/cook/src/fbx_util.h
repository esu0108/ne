#pragma once

// ufbx の型からの変換(src の FBX の読み込みだけが読む)

#include "ne/core/utf8.h"
#include "ne/core/types.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <ufbx.h>

#include <filesystem>
#include <string_view>

namespace ne::cook::fbx
{
    inline std::string_view view( const ufbx_string& s ) noexcept { return { s.data, s.length }; }

    inline std::filesystem::path path_of( const ufbx_string& s )
    {
        return utf8_to_path( view( s ) );
    }

    inline glm::vec3 to_glm( const ufbx_vec3& v ) noexcept
    {
        return { static_cast<float>( v.x ), static_cast<float>( v.y ), static_cast<float>( v.z ) };
    }

    inline glm::quat to_glm( const ufbx_quat& q ) noexcept
    {
        return glm::normalize( glm::quat( static_cast<float>( q.w ), static_cast<float>( q.x ), static_cast<float>( q.y ), static_cast<float>( q.z ) ) );
    }

    // ufbx の行列は 3 × 4(列ベクトル。最後の列が移動)
    inline glm::mat4 to_glm( const ufbx_matrix& m ) noexcept
    {
        glm::mat4 out( 1.0f );
        for( int c = 0; c < 4; ++c )
        {
            out[ c ] = glm::vec4( to_glm( m.cols[ c ] ), c == 3 ? 1.0f : 0.0f );
        }
        return out;
    }
}
