#include "ne/anim/clip.h"

#include "ne/asset/animation_file.h"

#include <algorithm>
#include <cmath>

namespace ne::anim
{
    namespace af = asset::animation_format;

    void clip::sample( float time, std::span<joint_transform> pose, std::span<std::optional<float>> morph_weights ) const noexcept
    {
        // 前後のフレームと、その間の位置
        const float position = duration > 0.0f ? std::clamp( time / duration, 0.0f, 1.0f ) * static_cast<float>( frame_count - 1 ) : 0.0f;
        const u32 index = std::min( static_cast<u32>( position ), frame_count - 2 );
        const float t = position - static_cast<float>( index );
        const float* a = frames.data() + static_cast<std::size_t>( index ) * frame_stride;
        const float* b = a + frame_stride;

        for( const af::track& track : tracks )
        {
            const bool constant = ( track.flags & af::track_flag_constant ) != 0;
            const float* p = ( constant ? constants.data() : a ) + track.offset;
            const float* q = constant ? p : b + track.offset;
            if( track.target == af::property::morph_weight )
            {
                if( track.joint < morph_weights.size() )
                {
                    morph_weights[ track.joint ] = p[ 0 ] + ( q[ 0 ] - p[ 0 ] ) * t;
                }
                continue;
            }
            if( track.joint >= pose.size() )
            {
                continue;
            }
            joint_transform& out = pose[ track.joint ];
            switch( track.target )
            {
            case af::property::morph_weight: break;
            case af::property::translation:
                out.translation = glm::mix( glm::vec3( p[ 0 ], p[ 1 ], p[ 2 ] ), glm::vec3( q[ 0 ], q[ 1 ], q[ 2 ] ), t );
                break;
            case af::property::scale:
                out.scale = glm::mix( glm::vec3( p[ 0 ], p[ 1 ], p[ 2 ] ), glm::vec3( q[ 0 ], q[ 1 ], q[ 2 ] ), t );
                break;
            case af::property::rotation:
            {
                const glm::quat r0( p[ 3 ], p[ 0 ], p[ 1 ], p[ 2 ] );
                glm::quat r1( q[ 3 ], q[ 0 ], q[ 1 ], q[ 2 ] );
                if( glm::dot( r0, r1 ) < 0.0f )
                {
                    r1 = -r1;
                }
                out.rotation = glm::normalize( r0 * ( 1.0f - t ) + r1 * t );   // nlerp(隣のフレームは近いので slerp との差は小さい)
                break;
            }
            }
        }
    }

    result<clip> clip::load( std::vector<std::byte> file, const guid& asset_id )
    {
        auto view = asset::animation_file_view::open( file );
        if( !view )
        {
            return view.error();
        }
        if( view->asset_guid() != asset_id )
        {
            return make_error( "ファイル内の GUID がマニフェストと一致しません" );
        }
        clip c;
        c.id = asset_id;
        c.skeleton_id = view->info().skeleton;
        c.duration = view->info().duration;
        c.frame_count = view->info().frame_count;
        c.frame_stride = view->info().frame_stride;
        c.tracks.assign( view->tracks().begin(), view->tracks().end() );
        c.frames.assign( view->frames().begin(), view->frames().end() );
        c.constants.assign( view->constants().begin(), view->constants().end() );
        for( const af::track& t : c.tracks )
        {
            if( t.target == af::property::morph_weight )
            {
                c.morph_count = std::max<u32>( c.morph_count, t.joint + 1u );
            }
        }
        return c;
    }
}
