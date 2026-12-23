// 数学の補助関数(ne/core/math.h)。視錐台(ne::math::extract_frustum)は、reversed-Z・遠方無限の射影で、クリップ空間の判定と一致する

#include "ne/core/math.h"

#include <doctest/doctest.h>

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <random>

using namespace ne;

TEST_CASE( "視錐台の平面の内外は、クリップ空間での内外と一致する(境界の近くを除く)" )
{
    const glm::mat4 projection = math::perspective_reversed_z( glm::radians( 50.0f ), 16.0f / 9.0f, 0.1f );
    const glm::mat4 view = glm::lookAt( glm::vec3( 0, 22, 30 ), glm::vec3( 0, -2, 0 ), glm::vec3( 0, 1, 0 ) );
    const glm::mat4 view_projection = projection * view;
    const math::frustum frustum = math::extract_frustum( view_projection );

    std::mt19937 rng( 3 );
    std::uniform_real_distribution<float> coordinate( -80.0f, 80.0f );
    int mismatches = 0;
    for( int i = 0; i < 200000; ++i )
    {
        const glm::vec3 p( coordinate( rng ), coordinate( rng ), coordinate( rng ) );
        const glm::vec4 clip = view_projection * glm::vec4( p, 1.0f );
        const bool inside_clip = clip.w > 0 && std::abs( clip.x ) <= clip.w && std::abs( clip.y ) <= clip.w && clip.z <= clip.w && clip.z >= 0;

        bool inside_planes = true;
        bool near_boundary = false;
        for( const glm::vec4& plane : frustum.planes )
        {
            const float distance = glm::dot( glm::vec3( plane ), p ) + plane.w;
            inside_planes = inside_planes && distance >= -1e-4f;
            near_boundary = near_boundary || std::abs( distance ) < 1e-3f;
        }
        if( inside_clip != inside_planes && !near_boundary )
        {
            ++mismatches;
        }
    }
    CHECK( mismatches == 0 );
    // 遠方無限なので、遠平面は常に内側になる平面 (0, 0, 0, 1)
    CHECK( frustum.planes[ 5 ] == glm::vec4( 0, 0, 0, 1 ) );
}

TEST_CASE( "Halton 列は、2 と 3 を底にした基数の逆順" )
{
    CHECK( math::halton( 1, 2 ) == 0.5f );
    CHECK( math::halton( 2, 2 ) == 0.25f );
    CHECK( math::halton( 3, 2 ) == 0.75f );
    CHECK( math::halton( 1, 3 ) == doctest::Approx( 1.0f / 3.0f ) );
    CHECK( math::halton( 4, 3 ) == doctest::Approx( 4.0f / 9.0f ) );   // 4 = 11(3 進)→ 0.11 = 1/3 + 1/9
}

TEST_CASE( "math::damp: 時定数で指数的に近づく(フレームの刻みによらない)。時定数 0 はすぐ、刻み 0 は進まない。damp_log は比で近づく" )
{
    CHECK( ne::math::damp_factor( 0.016f, 0.0f ) == 1.0f );
    CHECK( ne::math::damp_factor( 0.0f, 0.1f ) == 0.0f );
    CHECK( ne::math::damp_factor( -1.0f, 0.1f ) == 0.0f );
    CHECK( ne::math::damp_factor( 0.1f, 0.1f ) == doctest::Approx( 1.0f - std::exp( -1.0f ) ) );

    // 1 回で 0.1 秒進めても、0.01 秒を 10 回でも同じ所
    float once = ne::math::damp( 0.0f, 10.0f, 0.1f, 0.05f );
    float steps = 0.0f;
    for( int i = 0; i < 10; ++i )
    {
        steps = ne::math::damp( steps, 10.0f, 0.01f, 0.05f );
    }
    CHECK( once == doctest::Approx( steps ) );

    // 対数: 2 → 8 の途中は 2 と 8 の幾何平均の側(半分の時間で 4)
    const float half = std::log( 2.0f ) * 0.05f;   // 差が半分になる時間
    CHECK( ne::math::damp_log( 2.0f, 8.0f, half, 0.05f ) == doctest::Approx( 4.0f ) );
    CHECK( ne::math::damp( glm::vec2( 0.0f ), glm::vec2( 2.0f, 4.0f ), half, 0.05f ).y == doctest::Approx( 2.0f ) );
}

TEST_CASE( "math::box: 角はビットで max の側を選び、重なりは面が接するだけなら無し。移した箱は 8 つの角を囲む" )
{
    const math::box b{ glm::vec3( 0.0f, 1.0f, 2.0f ), glm::vec3( 1.0f, 3.0f, 6.0f ) };
    CHECK( b.corner( 0 ) == glm::vec3( 0.0f, 1.0f, 2.0f ) );
    CHECK( b.corner( 5 ) == glm::vec3( 1.0f, 1.0f, 6.0f ) );   // x と z が max
    CHECK( b.center() == glm::vec3( 0.5f, 2.0f, 4.0f ) );
    CHECK( b.radius() == doctest::Approx( std::sqrt( 1.0f + 4.0f + 16.0f ) * 0.5f ) );

    CHECK( b.overlaps( { glm::vec3( 0.5f, 2.0f, 5.0f ), glm::vec3( 2.0f, 4.0f, 7.0f ) } ) );
    CHECK_FALSE( b.overlaps( { glm::vec3( 1.0f, 1.0f, 2.0f ), glm::vec3( 2.0f, 3.0f, 6.0f ) } ) );   // x = 1 で接するだけ
    const math::box both = b.merged( { glm::vec3( -1.0f ), glm::vec3( 0.0f ) } );
    CHECK( both.min == glm::vec3( -1.0f ) );
    CHECK( both.max == b.max );

    // z 軸の周りに 90 度回して x に 10 動かす: x の幅は y の幅になる
    const glm::mat4 m = glm::translate( glm::mat4( 1.0f ), glm::vec3( 10.0f, 0.0f, 0.0f ) ) * glm::rotate( glm::mat4( 1.0f ), glm::half_pi<float>(), glm::vec3( 0, 0, 1 ) );
    const math::box moved = math::transform_box( m, b );
    CHECK( moved.min.x == doctest::Approx( 7.0f ) );
    CHECK( moved.max.x == doctest::Approx( 9.0f ) );
    CHECK( moved.min.y == doctest::Approx( 0.0f ).epsilon( 1e-5 ) );
    CHECK( moved.max.y == doctest::Approx( 1.0f ) );
    CHECK( moved.min.z == doctest::Approx( 2.0f ) );
}
