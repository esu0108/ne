// デバッグ描画: 形ごとの線の数、このフレームだけの線と時間の付いた線、隠れる線と重ねる線、光とカメラの形

#include "ne/scene/camera.h"
#include "ne/scene/debug_draw.h"

#include <doctest/doctest.h>

#include <entt/entity/registry.hpp>

using namespace ne;

TEST_CASE( "debug_draw: 形ごとの線の数(頂点は2つで1本)" )
{
    scene::debug_draw debug;
    const auto count = [ & ]( auto&& draw ) {
        draw();
        return debug.take( 0.0f ).depth_tested.size() / 2;
    };
    CHECK( count( [ & ] { debug.line( glm::vec3( 0.0f ), glm::vec3( 1.0f ) ); } ) == 1 );
    CHECK( count( [ & ] { debug.arrow( glm::vec3( 0.0f ), glm::vec3( 0.0f, 0.0f, 2.0f ) ); } ) == 5 );
    CHECK( count( [ & ] { debug.axes( glm::mat4( 1.0f ) ); } ) == 3 );
    CHECK( count( [ & ] { debug.box( glm::mat4( 1.0f ), glm::vec3( 1.0f ) ); } ) == 12 );
    CHECK( count( [ & ] { debug.sphere( glm::vec3( 0.0f ), 1.0f ); } ) == 96 );
    CHECK( count( [ & ] { debug.capsule( glm::mat4( 1.0f ), 1.0f, 0.5f ); } ) == 132 );
    CHECK( count( [ & ] { debug.cone( glm::mat4( 1.0f ), 2.0f, 0.5f ); } ) == 36 );
    CHECK( count( [ & ] { debug.frustum( glm::mat4( 1.0f ), 1.0f, 1.5f, 0.1f, 10.0f ); } ) == 12 );
    CHECK( count( [ & ] { debug.grid( glm::vec3( 0.0f ), 4, 1.0f ); } ) == 10 );
    CHECK( count( [ & ] { debug.arrow( glm::vec3( 1.0f ), glm::vec3( 1.0f ) ); } ) == 0 );   // 長さ 0
}

TEST_CASE( "debug_draw: 箱の角と色、隠れない線は overlay に入る" )
{
    scene::debug_draw debug;
    glm::mat4 world( 1.0f );
    world[ 3 ] = glm::vec4( 10.0f, 0.0f, 0.0f, 1.0f );
    debug.box( world, glm::vec3( 1.0f, 2.0f, 3.0f ), { .color = glm::vec4( 1.0f, 0.0f, 0.0f, 0.5f ) } );
    debug.line( glm::vec3( 0.0f ), glm::vec3( 1.0f ), { .depth_test = false } );
    const scene::debug_lines lines = debug.take( 0.0f );
    REQUIRE( lines.depth_tested.size() == 24 );
    REQUIRE( lines.overlay.size() == 2 );
    glm::vec3 lo( 1e9f ), hi( -1e9f );
    for( const scene::debug_vertex& v : lines.depth_tested )
    {
        lo = glm::min( lo, v.position );
        hi = glm::max( hi, v.position );
        CHECK( v.color == ( 0xFFu | 0x80u << 24 ) );   // RGBA8(R が下位)
    }
    CHECK( lo == glm::vec3( 9.0f, -2.0f, -3.0f ) );
    CHECK( hi == glm::vec3( 11.0f, 2.0f, 3.0f ) );
}

TEST_CASE( "debug_draw: このフレームだけの線は取り出すと消え、時間の付いた線は時間が過ぎるまで残る。無効の間は捨てる" )
{
    scene::debug_draw debug;
    debug.line( glm::vec3( 0.0f ), glm::vec3( 1.0f ) );
    debug.line( glm::vec3( 0.0f ), glm::vec3( 2.0f ), { .duration = 0.25f } );
    CHECK( debug.take( 0.1f ).depth_tested.size() == 4 );
    CHECK( debug.take( 0.1f ).depth_tested.size() == 2 );   // 残り 0.15 → 0.05
    CHECK( debug.take( 0.1f ).depth_tested.size() == 2 );   // 0.05 → 消える
    CHECK( debug.take( 0.1f ).empty() );

    debug.set_enabled( false );
    debug.sphere( glm::vec3( 0.0f ), 1.0f );
    CHECK( debug.take( 0.0f ).empty() );
    debug.set_enabled( true );
    debug.line( glm::vec3( 0.0f ), glm::vec3( 1.0f ), { .duration = 10.0f } );
    debug.clear();
    CHECK( debug.take( 0.0f ).empty() );
}

TEST_CASE( "draw_lights / draw_cameras: 点光源は球、スポットは円錐、カメラは視錐台(skip は描かない)" )
{
    entt::registry registry;
    const entt::entity point = registry.create();
    registry.emplace<scene::transform>( point, scene::transform{ .position = glm::vec3( 0.0f, 3.0f, 0.0f ) } );
    registry.emplace<scene::point_light>( point, scene::point_light{ .range = 4.0f } );
    const entt::entity spot = registry.create();
    registry.emplace<scene::transform>( spot );
    registry.emplace<scene::spot_light>( spot );
    const entt::entity cam_a = registry.create();
    registry.emplace<scene::transform>( cam_a );
    registry.emplace<scene::camera>( cam_a );
    const entt::entity cam_b = registry.create();
    registry.emplace<scene::transform>( cam_b );
    registry.emplace<scene::camera>( cam_b );

    scene::debug_draw debug;
    scene::draw_lights( registry, debug );
    const scene::debug_lines lights = debug.take( 0.0f );
    CHECK( lights.depth_tested.size() / 2 == 96 + 36 );
    float top = -1e9f;
    for( const scene::debug_vertex& v : lights.depth_tested )
    {
        top = std::max( top, v.position.y );
    }
    CHECK( top == doctest::Approx( 7.0f ) );   // 点光源の球の上端(3 + 4)

    scene::draw_cameras( registry, debug, 16.0f / 9.0f, 10.0f, cam_a );
    CHECK( debug.take( 0.0f ).depth_tested.size() / 2 == 12 );
}
