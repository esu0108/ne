// 被写界深度の錯乱円(render::circle_of_confusion。シェーダーと同じ式 shader::dof_coc_radius)

#include "ne/render/depth_of_field.h"
#include "ne/render/render_feature.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace ne;
using namespace ne::render;

namespace
{
    render_camera camera_with( float vertical_fov_degrees, float near_plane )
    {
        return render_camera::from( glm::mat4( 1.0f ), math::perspective_reversed_z( glm::radians( vertical_fov_degrees ), 16.0f / 9.0f, near_plane ) );
    }

    float depth_at( float distance, float near_plane )
    {
        return near_plane / distance;   // reversed-Z・遠方無限
    }
}

TEST_SUITE( "depth_of_field" )
{
    TEST_CASE( "render_camera は射影から近い面と縦の画角を読む(ジッターに影響されない)" )
    {
        render_camera camera = camera_with( 50.0f, 0.1f );
        camera.set_jitter( glm::vec2( 0.3f, -0.2f ), 320, 180 );
        CHECK( camera.near_plane() == doctest::Approx( 0.1f ) );
        CHECK( camera.vertical_fov() == doctest::Approx( glm::radians( 50.0f ) ) );
    }

    TEST_CASE( "薄いレンズ: 縦 50 度(焦点距離 約 26 mm)、6 m にピント、F2.8、高さ 1080 ピクセル" )
    {
        const float near_plane = 0.1f;
        const std::optional<circle_of_confusion> coc =
            circle_of_confusion::of( { .focus_distance = 6.0f, .f_stop = 2.8f, .sensor_height = 0.024f }, camera_with( 50.0f, near_plane ), 1080 );
        REQUIRE( coc );
        // f = 0.012 ÷ tan 25° = 0.02573 m、無限遠の直径 = f² ÷ ( 2.8 × ( 6 − f ) ) = 3.959e-5 m → 半径 0.5 × 直径 × 1080 ÷ 0.024
        CHECK( coc->scale == doctest::Approx( 0.8908f ).epsilon( 0.001 ) );
        CHECK( coc->focus_ratio == doctest::Approx( 60.0f ) );
        CHECK( coc->radius_at_depth( 0.0f ) == doctest::Approx( coc->scale ) );                         // 無限遠
        CHECK( coc->radius_at_depth( depth_at( 6.0f, near_plane ) ) == doctest::Approx( 0.0f ).epsilon( 1e-5 ) );   // ピント
        CHECK( coc->radius_at_depth( depth_at( 20.0f, near_plane ) ) == doctest::Approx( 0.7f * coc->scale ) );
        CHECK( coc->radius_at_depth( depth_at( 3.0f, near_plane ) ) == doctest::Approx( -coc->scale ) );   // 手前は負
        CHECK( coc->largest_radius() == doctest::Approx( 59.0f * coc->scale ) );                          // 近い面
    }

    TEST_CASE( "ぼけは焦点距離の 2 乗に比例し、F値に反比例する" )
    {
        const camera_lens lens{ .focus_distance = 6.0f, .f_stop = 2.8f, .sensor_height = 0.024f };
        const float wide = circle_of_confusion::of( lens, camera_with( 50.0f, 0.1f ), 1080 )->scale;
        const float open = circle_of_confusion::of( { .focus_distance = 6.0f, .f_stop = 1.4f, .sensor_height = 0.024f }, camera_with( 50.0f, 0.1f ), 1080 )->scale;
        CHECK( open == doctest::Approx( 2.0f * wide ) );
        const float tele = circle_of_confusion::of( lens, camera_with( 20.0f, 0.1f ), 1080 )->scale;
        const float ratio = std::tan( glm::radians( 25.0f ) ) / std::tan( glm::radians( 10.0f ) );   // 焦点距離の比
        CHECK( tele == doctest::Approx( wide * ratio * ratio ).epsilon( 0.01 ) );
    }

    TEST_CASE( "ぼけないレンズ: ピンホール(F値 0)、ピントが焦点距離以下" )
    {
        const render_camera camera = camera_with( 50.0f, 0.1f );
        CHECK_FALSE( circle_of_confusion::of( { .focus_distance = 6.0f, .f_stop = 0.0f }, camera, 1080 ) );
        CHECK_FALSE( circle_of_confusion::of( { .focus_distance = 0.02f, .f_stop = 2.8f }, camera, 1080 ) );
        CHECK_FALSE( circle_of_confusion::of( { .focus_distance = 6.0f, .f_stop = 2.8f, .sensor_height = 0.0f }, camera, 1080 ) );
    }
}
