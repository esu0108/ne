#include "ne/render/depth_of_field.h"

#include "ne/render/render_feature.h"

#include "interop/depth_of_field.h"

#include <algorithm>
#include <cmath>

namespace ne::render
{
    std::optional<circle_of_confusion> circle_of_confusion::of( const camera_lens& lens, const render_camera& camera, u32 height ) noexcept
    {
        const float near_plane = camera.near_plane();
        const float focal_length = lens.sensor_height * 0.5f / std::tan( camera.vertical_fov() * 0.5f );
        if( !( lens.f_stop > 0.0f ) || !( lens.sensor_height > 0.0f ) || !( near_plane > 0.0f ) || !( lens.focus_distance > focal_length ) )
        {
            return std::nullopt;
        }
        const float diameter = focal_length * focal_length / ( lens.f_stop * ( lens.focus_distance - focal_length ) );   // 無限遠、メートル
        return circle_of_confusion{
            .scale = 0.5f * diameter * static_cast<float>( height ) / lens.sensor_height,
            .focus_ratio = lens.focus_distance / near_plane,
        };
    }

    float circle_of_confusion::radius_at_depth( float depth ) const noexcept
    {
        return shader::dof_coc_radius( scale, focus_ratio, depth );
    }

    float circle_of_confusion::largest_radius() const noexcept
    {
        return std::max( std::abs( radius_at_depth( 0.0f ) ), std::abs( radius_at_depth( 1.0f ) ) );   // 半径は深度について単調
    }
}
