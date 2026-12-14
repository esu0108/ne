// カスケードシャドウの計算(ne/render/shadow_cascades.h)

#include "ne/render/shadow_cascades.h"

#include <doctest/doctest.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <random>

using namespace ne;
using namespace ne::render;

namespace
{
    const glm::vec3 light_direction = glm::normalize( glm::vec3( -0.4f, -1.0f, -0.6f ) );
    const glm::mat4 projection = math::perspective_reversed_z( glm::radians( 50.0f ), 16.0f / 9.0f, 0.1f );

    // ワールドの点の、シャドウマップの上のテクセル単位の位置
    glm::vec2 texel_position( const shadow_cascade& cascade, const glm::vec4& point, u32 resolution )
    {
        return glm::vec2( cascade.view_projection * point ) * ( static_cast<float>( resolution ) * 0.5f );
    }

    bool is_integer( float value, float tolerance ) { return std::abs( value - std::round( value ) ) < tolerance; }
}

TEST_CASE( "どんなカメラでも、区間の点はそのカスケードのマップに収まり、原点はテクセルの格子に乗る" )
{
    const shadow_settings settings;
    std::mt19937 rng( 4 );
    std::uniform_real_distribution<float> unit( 0.0f, 1.0f );
    float worst_xy = 0.0f;
    float worst_depth_low = 1.0f;
    float worst_depth_high = 0.0f;

    for( int trial = 0; trial < 200; ++trial )
    {
        const glm::vec3 eye( unit( rng ) * 40 - 20, unit( rng ) * 30, unit( rng ) * 40 - 20 );
        const glm::vec3 target = eye + glm::normalize( glm::vec3( unit( rng ) - 0.5f, unit( rng ) - 0.7f, unit( rng ) - 0.5f ) );
        const glm::mat4 view = glm::lookAt( eye, target, glm::vec3( 0, 1, 0 ) );
        const shadow_cascade_set set = compute_shadow_cascades( view, projection, light_direction, settings );
        REQUIRE( set.count == 4 );

        const glm::mat4 inverse_view = glm::inverse( view );
        float previous_far = 0.1f;
        for( u32 i = 0; i < set.count; ++i )
        {
            const shadow_cascade& cascade = set.cascades[ i ];
            CHECK( cascade.split_near == previous_far );
            CHECK( cascade.split_far > cascade.split_near );
            previous_far = cascade.split_far;

            for( int k = 0; k < 500; ++k )
            {
                const float d = cascade.split_near + ( cascade.split_far - cascade.split_near ) * unit( rng );
                const float x = ( unit( rng ) * 2 - 1 ) * d / projection[ 0 ][ 0 ];
                const float y = ( unit( rng ) * 2 - 1 ) * d / projection[ 1 ][ 1 ];
                const glm::vec4 p = cascade.view_projection * ( inverse_view * glm::vec4( x, y, -d, 1 ) );
                worst_xy = std::max( { worst_xy, std::abs( p.x ), std::abs( p.y ) } );
                worst_depth_low = std::min( worst_depth_low, p.z );
                worst_depth_high = std::max( worst_depth_high, p.z );
            }

            const glm::vec2 origin = texel_position( cascade, glm::vec4( 0, 0, 0, 1 ), settings.resolution );
            CHECK( is_integer( origin.x, 1e-2f ) );
            CHECK( is_integer( origin.y, 1e-2f ) );
        }
        CHECK( set.cascades[ 3 ].split_far == doctest::Approx( settings.distance ).epsilon( 1e-6 ) );

        // カメラを回しても、境界球の大きさは変わらない
        const glm::mat4 turned =
            glm::lookAt( eye, eye + glm::normalize( glm::vec3( unit( rng ) - 0.5f, unit( rng ) - 0.5f, unit( rng ) - 0.5f ) ),
                         glm::vec3( 0, 1, 0 ) );
        const shadow_cascade_set turned_set = compute_shadow_cascades( turned, projection, light_direction, settings );
        for( u32 i = 0; i < set.count; ++i )
        {
            CHECK( set.cascades[ i ].radius == turned_set.cascades[ i ].radius );
        }
    }
    MESSAGE( "xy の最大 " << worst_xy << "、深度 [" << worst_depth_low << ", " << worst_depth_high << "]" );
    CHECK( worst_xy <= 1.0f );
    CHECK( worst_depth_low >= 0.0f );
    CHECK( worst_depth_high <= 1.0f );
}

TEST_CASE( "カメラが少し動いても、影はテクセルの整数倍だけ動く(揺れない)" )
{
    const shadow_settings settings;
    const glm::mat4 v1 = glm::lookAt( glm::vec3( 0, 10, 10 ), glm::vec3( 0, 0, 0 ), glm::vec3( 0, 1, 0 ) );
    const glm::mat4 v2 = glm::lookAt( glm::vec3( 0.013f, 10, 10 ), glm::vec3( 0.013f, 0, 0 ), glm::vec3( 0, 1, 0 ) );
    const shadow_cascade_set a = compute_shadow_cascades( v1, projection, light_direction, settings );
    const shadow_cascade_set b = compute_shadow_cascades( v2, projection, light_direction, settings );

    const glm::vec4 point( 3.3f, 0.2f, -1.7f, 1 );
    const glm::vec2 shift = texel_position( b.cascades[ 0 ], point, settings.resolution ) -
                            texel_position( a.cascades[ 0 ], point, settings.resolution );
    CHECK( is_integer( shift.x, 2e-2f ) );
    CHECK( is_integer( shift.y, 2e-2f ) );
}

TEST_CASE( "GPU に渡す形は、カスケードの行列・分割と影の距離を持つ" )
{
    const shadow_settings settings;
    const glm::mat4 view = glm::lookAt( glm::vec3( 0, 10, 10 ), glm::vec3( 0, 0, 0 ), glm::vec3( 0, 1, 0 ) );
    const shadow_cascade_set set = compute_shadow_cascades( view, projection, light_direction, settings );
    const shader::shadow_cascades gpu = to_gpu( set, settings );

    CHECK( gpu.header.count == set.count );
    CHECK( gpu.header.distance == set.cascades[ set.count - 1 ].split_far );
    for( u32 i = 0; i < set.count; ++i )
    {
        CHECK( gpu.cascades[ i ].view_projection == set.cascades[ i ].view_projection );
        CHECK( gpu.cascades[ i ].split_near == set.cascades[ i ].split_near );
        CHECK( gpu.cascades[ i ].split_far == set.cascades[ i ].split_far );
    }
}
