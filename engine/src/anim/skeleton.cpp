#include "ne/anim/skeleton.h"

#include "ne/asset/skeleton_file.h"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cstring>

namespace ne::anim
{
    glm::mat4 joint_transform::matrix() const noexcept
    {
        glm::mat4 m = glm::mat4_cast( rotation );
        m[ 0 ] *= scale.x;
        m[ 1 ] *= scale.y;
        m[ 2 ] *= scale.z;
        m[ 3 ] = glm::vec4( translation, 1.0f );
        return m;
    }

    i32 skeleton::find_joint( std::string_view name ) const noexcept
    {
        for( std::size_t i = 0; i < names.size(); ++i )
        {
            if( names[ i ] == name )
            {
                return static_cast<i32>( i );
            }
        }
        return -1;
    }

    result<skeleton> skeleton::load( std::vector<std::byte> file, const guid& asset_id )
    {
        auto view = asset::skeleton_file_view::open( file );
        if( !view )
        {
            return view.error();
        }
        if( view->asset_guid() != asset_id )
        {
            return make_error( "ファイル内の GUID がマニフェストと一致しません" );
        }
        skeleton s;
        s.id = asset_id;
        for( std::size_t i = 0; i < view->joints().size(); ++i )
        {
            const auto& j = view->joints()[ i ];
            s.parents.push_back( j.parent );
            s.rest.push_back( { glm::make_vec3( j.translation ), glm::quat( j.rotation[ 3 ], j.rotation[ 0 ], j.rotation[ 1 ], j.rotation[ 2 ] ),
                                glm::make_vec3( j.scale ) } );
            const auto& text = view->names()[ i ].text;
            s.names.emplace_back( text, strnlen( text, sizeof( text ) ) );
        }
        s.skin_joints.assign( view->skin_joints().begin(), view->skin_joints().end() );
        for( const auto& m : view->inverse_bind() )
        {
            s.inverse_bind.push_back( glm::make_mat4( m.m ) );
        }
        return s;
    }

    void local_to_model( const skeleton& skel, std::span<const joint_transform> local, std::span<glm::mat4> model ) noexcept
    {
        const std::size_t count = std::min( { skel.parents.size(), local.size(), model.size() } );
        for( std::size_t i = 0; i < count; ++i )
        {
            const i32 parent = skel.parents[ i ];
            model[ i ] = parent == no_parent ? local[ i ].matrix() : model[ static_cast<std::size_t>( parent ) ] * local[ i ].matrix();
        }
    }

    void skin_matrices( const skeleton& skel, std::span<const glm::mat4> model, std::span<glm::mat4> skin ) noexcept
    {
        const std::size_t count = std::min( skel.skin_joints.size(), skin.size() );
        for( std::size_t i = 0; i < count; ++i )
        {
            skin[ i ] = model[ skel.skin_joints[ i ] ] * skel.inverse_bind[ i ];
        }
    }
}
