#include "animation_builder.h"

#include "ne/asset/animation_file.h"
#include "ne/asset/skeleton_file.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ne::cook
{
    namespace af = asset::animation_format;
    namespace sf = asset::skeleton_format;

    namespace
    {
        // すべてのフレームが最初のフレームと同じ(許す差: 移動と拡大 1e-5、回転 1e-6)
        bool is_constant( const animation_data::channel& channel, u32 components )
        {
            const float tolerance = channel.target == af::property::rotation ? 1e-6f : 1e-5f;
            for( std::size_t i = components; i < channel.values.size(); ++i )
            {
                if( std::fabs( channel.values[ i ] - channel.values[ i % components ] ) > tolerance )
                {
                    return false;
                }
            }
            return true;
        }
    }

    std::vector<std::byte> build_skeleton_file( const skeleton_data& skeleton, const guid& id )
    {
        asset::skeleton_file_contents contents;
        contents.id = id;
        for( const skeleton_data::joint& j : skeleton.joints )
        {
            sf::joint out = {};
            out.parent = j.parent;
            out.translation[ 0 ] = j.translation.x;
            out.translation[ 1 ] = j.translation.y;
            out.translation[ 2 ] = j.translation.z;
            out.rotation[ 0 ] = j.rotation.x;
            out.rotation[ 1 ] = j.rotation.y;
            out.rotation[ 2 ] = j.rotation.z;
            out.rotation[ 3 ] = j.rotation.w;
            out.scale[ 0 ] = j.scale.x;
            out.scale[ 1 ] = j.scale.y;
            out.scale[ 2 ] = j.scale.z;
            contents.joints.push_back( out );

            sf::joint_name name = {};
            std::memcpy( name.text, j.name.data(), std::min( j.name.size(), sizeof( name.text ) - 1 ) );   // 長い名前は切る
            contents.names.push_back( name );
        }
        contents.skin_joints = skeleton.skin_joints;
        for( const glm::mat4& m : skeleton.inverse_bind )
        {
            sf::matrix out;
            std::memcpy( out.m, &m[ 0 ][ 0 ], sizeof( out.m ) );
            contents.inverse_bind.push_back( out );
        }
        return asset::build_skeleton_file( contents );
    }

    std::vector<std::byte> build_animation_file( const animation_data& animation, const guid& id, const guid& skeleton )
    {
        asset::animation_file_contents contents;
        contents.id = id;
        contents.skeleton = skeleton;
        contents.duration = animation.duration;
        contents.frame_count = animation.frame_count;

        // トラックの位置: 変わらないものは定数へ、それ以外はフレームの中に順に並べる
        std::vector<const animation_data::channel*> animated;
        for( const animation_data::channel& channel : animation.channels )
        {
            const u32 components = af::component_count( channel.target );
            af::track track = { channel.joint, channel.target, 0, 0 };
            if( is_constant( channel, components ) )
            {
                track.flags = af::track_flag_constant;
                track.offset = static_cast<u32>( contents.constants.size() );
                contents.constants.insert( contents.constants.end(), channel.values.begin(), channel.values.begin() + components );
            }
            else
            {
                track.offset = contents.frame_stride;
                contents.frame_stride += components;
                animated.push_back( &channel );
            }
            contents.tracks.push_back( track );
        }

        contents.frames.reserve( static_cast<std::size_t>( contents.frame_count ) * contents.frame_stride );
        for( u32 f = 0; f < contents.frame_count; ++f )
        {
            for( const animation_data::channel* channel : animated )
            {
                const u32 components = af::component_count( channel->target );
                const auto begin = channel->values.begin() + static_cast<std::ptrdiff_t>( f ) * components;
                contents.frames.insert( contents.frames.end(), begin, begin + components );
            }
        }
        return asset::build_animation_file( contents );
    }
}
