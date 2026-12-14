#include "ne/app/input_focus.h"
#include "ne/core/math.h"
#include "ne/editor/gizmo.h"
#include "ne/scene/debug_draw.h"
#include "ne/scene/hierarchy.h"
#include "support/pointer_input.h"

#include <doctest/doctest.h>

#include <array>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/matrix_transform.hpp>

using namespace ne;

namespace
{
    static_assert( app::input_layer<editor::gizmo> );

    // 800 × 600 の画面。target を画面の中心に、そこから +Z へ 10 m 離れて見る(1 m は約 52 ピクセル)
    ui::world_camera camera_at( glm::vec3 target )
    {
        const glm::mat4 view = glm::lookAt( target + glm::vec3( 0.0f, 0.0f, 10.0f ), target, glm::vec3( 0.0f, 1.0f, 0.0f ) );
        const glm::mat4 projection = math::perspective_reversed_z( glm::radians( 60.0f ), 800.0f / 600.0f, 0.1f );
        return ui::world_camera::from( view, projection, glm::vec2( 800.0f, 600.0f ) );
    }

    platform::input_state press( glm::vec2 p )
    {
        platform::input_state s = test::press_at( p );
        s.buttons_pressed.set( static_cast<u8>( platform::mouse_button::left ) );
        return s;
    }

    // 画面の中心(400, 300)にあるエンティティのハンドルを、from で押して to まで動かす
    void drag( editor::gizmo& gizmo, entt::registry& registry, entt::entity e, const ui::world_camera& camera, glm::vec2 from, glm::vec2 to )
    {
        gizmo.update( registry, e, test::at( from ), camera, true );
        REQUIRE( gizmo.wants_pointer() );
        gizmo.update( registry, e, press( from ), camera, true );
        REQUIRE( gizmo.dragging() );
        gizmo.update( registry, e, test::held_at( to ), camera, true );
    }

    struct fixture
    {
        entt::registry registry;
        entt::entity e = registry.create();
        editor::gizmo gizmo;
        ui::world_camera camera = camera_at( glm::vec3( 0.0f ) );

        fixture() { registry.emplace<scene::transform>( e ); }
        scene::transform& transform() { return registry.get<scene::transform>( e ); }
    };
}

TEST_CASE_FIXTURE( fixture, "editor::gizmo: 移動の矢印は軸の向きにだけ動かす。離すまで続け、Esc で戻す" )
{
    SUBCASE( "X の矢印(右へ 110 ピクセルの線)を右上へ動かすと、X だけ動く" )
    {
        drag( gizmo, registry, e, camera, glm::vec2( 460.0f, 300.0f ), glm::vec2( 520.0f, 250.0f ) );
        CHECK( transform().position.x == doctest::Approx( 60.0f * camera.pixel_size_at( 10.0f ) ).epsilon( 0.02 ) );
        CHECK( transform().position.y == doctest::Approx( 0.0f ) );
        CHECK( transform().position.z == doctest::Approx( 0.0f ) );
        gizmo.update( registry, e, test::release_at( glm::vec2( 520.0f, 250.0f ) ), camera, true );
        CHECK_FALSE( gizmo.dragging() );
        CHECK( transform().position.x > 1.0f );
    }
    SUBCASE( "Esc で元に戻して離す" )
    {
        drag( gizmo, registry, e, camera, glm::vec2( 460.0f, 300.0f ), glm::vec2( 520.0f, 300.0f ) );
        REQUIRE( transform().position.x > 0.0f );
        platform::input_state escape = test::held_at( glm::vec2( 520.0f, 300.0f ) );
        escape.keys_pressed.set( static_cast<u8>( platform::key::escape ) );
        gizmo.update( registry, e, escape, camera, true );
        CHECK_FALSE( gizmo.dragging() );
        CHECK( transform().position == glm::vec3( 0.0f ) );
    }
    SUBCASE( "手前の UI の上(pointer_allowed が false)と、ハンドルから離れた所ではつかまない" )
    {
        gizmo.update( registry, e, press( glm::vec2( 460.0f, 300.0f ) ), camera, false );
        CHECK_FALSE( gizmo.wants_pointer() );
        CHECK_FALSE( gizmo.dragging() );
        gizmo.update( registry, e, press( glm::vec2( 600.0f, 450.0f ) ), camera, true );
        CHECK_FALSE( gizmo.dragging() );
    }
}

TEST_CASE_FIXTURE( fixture, "editor::gizmo: local ではエンティティの軸で動かす" )
{
    transform().rotation = glm::angleAxis( glm::half_pi<float>(), glm::vec3( 0.0f, 0.0f, 1.0f ) );   // X が上を向く
    gizmo.set_space( editor::gizmo_space::local );
    drag( gizmo, registry, e, camera, glm::vec2( 400.0f, 240.0f ), glm::vec2( 400.0f, 200.0f ) );
    CHECK( transform().position.x == doctest::Approx( 0.0f ).epsilon( 0.001 ) );
    CHECK( transform().position.y == doctest::Approx( 40.0f * camera.pixel_size_at( 10.0f ) ).epsilon( 0.02 ) );
}

TEST_CASE_FIXTURE( fixture, "editor::gizmo: 回転の輪は、画面の上で回した角度だけその軸の周りに回す" )
{
    gizmo.set_mode( editor::gizmo_mode::rotate );
    // Z の輪(画面に向いた円。半径 110 ピクセル)の右上から真上へ: 画面で反時計回りに 45 度
    const float r = 110.0f / std::sqrt( 2.0f );
    drag( gizmo, registry, e, camera, glm::vec2( 400.0f + r, 300.0f - r ), glm::vec2( 400.0f, 190.0f ) );
    const glm::vec3 x = transform().rotation * glm::vec3( 1.0f, 0.0f, 0.0f );
    CHECK( x.x == doctest::Approx( std::cos( glm::quarter_pi<float>() ) ).epsilon( 0.01 ) );
    CHECK( x.y == doctest::Approx( std::sin( glm::quarter_pi<float>() ) ).epsilon( 0.01 ) );
    CHECK( x.z == doctest::Approx( 0.0f ) );
}

TEST_CASE_FIXTURE( fixture, "editor::gizmo: 大きさの箱は軸ごとに、中心の箱は全体を変える" )
{
    gizmo.set_mode( editor::gizmo_mode::scale );
    SUBCASE( "X の軸を、軸の長さの半分だけ外へ: 1.5 倍" )
    {
        drag( gizmo, registry, e, camera, glm::vec2( 460.0f, 300.0f ), glm::vec2( 515.0f, 300.0f ) );
        CHECK( transform().scale.x == doctest::Approx( 1.5f ).epsilon( 0.01 ) );
        CHECK( transform().scale.y == doctest::Approx( 1.0f ) );
        CHECK( transform().scale.z == doctest::Approx( 1.0f ) );
    }
    SUBCASE( "中心を右へ軸の長さだけ: 全体が 2 倍" )
    {
        drag( gizmo, registry, e, camera, glm::vec2( 402.0f, 301.0f ), glm::vec2( 512.0f, 301.0f ) );
        CHECK( transform().scale == glm::vec3( 2.0f ) );
    }
}

TEST_CASE( "editor::gizmo: 親を持つエンティティは、ワールドで動かした値を親から見た値に直して書く" )
{
    entt::registry registry;
    const entt::entity parent = registry.create();
    registry.emplace<scene::transform>( parent, scene::transform{ .position = glm::vec3( 5.0f, 0.0f, 0.0f ),
                                                                  .rotation = glm::angleAxis( glm::half_pi<float>(), glm::vec3( 0.0f, 1.0f, 0.0f ) ) } );
    const entt::entity child = registry.create();
    registry.emplace<scene::transform>( child );
    REQUIRE( scene::set_parent( registry, child, parent, false ) );

    const ui::world_camera camera = camera_at( glm::vec3( 5.0f, 0.0f, 0.0f ) );
    editor::gizmo gizmo;
    SUBCASE( "移動(ワールドの X)" )
    {
        drag( gizmo, registry, child, camera, glm::vec2( 460.0f, 300.0f ), glm::vec2( 520.0f, 300.0f ) );
        const glm::vec3 world = scene::world_pose( registry, child ).position;
        CHECK( world.x == doctest::Approx( 5.0f + 60.0f * camera.pixel_size_at( 10.0f ) ).epsilon( 0.02 ) );
        CHECK( world.z == doctest::Approx( 0.0f ).epsilon( 0.001 ) );
        // 親は Y の周りに 90 度回っているので、親から見るとワールドの X は +Z
        CHECK( registry.get<scene::transform>( child ).position.z > 1.0f );
        CHECK( registry.get<scene::transform>( child ).position.x == doctest::Approx( 0.0f ).epsilon( 0.001 ) );
    }
    SUBCASE( "回転(ワールドの Z の周り)" )
    {
        gizmo.set_mode( editor::gizmo_mode::rotate );
        const float r = 110.0f / std::sqrt( 2.0f );
        drag( gizmo, registry, child, camera, glm::vec2( 400.0f + r, 300.0f - r ), glm::vec2( 400.0f, 190.0f ) );
        const glm::vec3 up = scene::world_pose( registry, child ).rotation * glm::vec3( 0.0f, 1.0f, 0.0f );
        CHECK( up.x == doctest::Approx( -std::sin( glm::quarter_pi<float>() ) ).epsilon( 0.01 ) );
        CHECK( up.y == doctest::Approx( std::cos( glm::quarter_pi<float>() ) ).epsilon( 0.01 ) );
    }
}

TEST_CASE_FIXTURE( fixture, "editor::gizmo::draw: 物の陰でも見える線で描き、選んでいなければ描かない" )
{
    scene::debug_draw debug;
    for( const editor::gizmo_mode mode : { editor::gizmo_mode::translate, editor::gizmo_mode::rotate, editor::gizmo_mode::scale } )
    {
        gizmo.set_mode( mode );
        gizmo.draw( registry, e, camera, debug );
        const scene::debug_lines lines = debug.take( 0.0f );
        CHECK_FALSE( lines.overlay.empty() );
        CHECK( lines.depth_tested.empty() );
        CHECK( lines.overlay.front().width == 3.0f );
    }
    gizmo.draw( registry, entt::null, camera, debug );
    CHECK( debug.take( 0.0f ).empty() );
}

TEST_CASE_FIXTURE( fixture, "editor::gizmo: いくつか選ぶと、主の動きをほかにも当てる(移動はずらす、回転は主の周り)。Esc で全部戻す" )
{
    const entt::entity other = registry.create();
    registry.emplace<scene::transform>( other, scene::transform{ .position = glm::vec3( 2.0f, 0.0f, 0.0f ) } );
    const std::array<entt::entity, 1> others{ other };
    const auto drag_all = [ & ]( glm::vec2 from, glm::vec2 to ) {
        gizmo.update( registry, e, test::at( from ), camera, true, others );
        gizmo.update( registry, e, press( from ), camera, true, others );
        REQUIRE( gizmo.dragging() );
        gizmo.update( registry, e, test::held_at( to ), camera, true, others );
    };
    SUBCASE( "移動: 同じだけずらす" )
    {
        drag_all( glm::vec2( 460.0f, 300.0f ), glm::vec2( 520.0f, 300.0f ) );
        const float moved = transform().position.x;
        REQUIRE( moved > 0.5f );
        CHECK( registry.get<scene::transform>( other ).position.x == doctest::Approx( 2.0f + moved ) );
        CHECK( registry.get<scene::transform>( other ).position.y == doctest::Approx( 0.0f ) );

        platform::input_state escape = test::held_at( glm::vec2( 520.0f, 300.0f ) );
        escape.keys_pressed.set( static_cast<u8>( platform::key::escape ) );
        gizmo.update( registry, e, escape, camera, true, others );
        CHECK( transform().position == glm::vec3( 0.0f ) );
        CHECK( registry.get<scene::transform>( other ).position == glm::vec3( 2.0f, 0.0f, 0.0f ) );
    }
    SUBCASE( "回転: 主の位置の周りに回し、向きも回す" )
    {
        gizmo.set_mode( editor::gizmo_mode::rotate );
        const float r = 110.0f / std::sqrt( 2.0f );
        drag_all( glm::vec2( 400.0f + r, 300.0f - r ), glm::vec2( 400.0f, 190.0f ) );   // Z の周りに 45 度
        const scene::transform& t = registry.get<scene::transform>( other );
        CHECK( t.position.x == doctest::Approx( 2.0f * std::cos( glm::quarter_pi<float>() ) ).epsilon( 0.01 ) );
        CHECK( t.position.y == doctest::Approx( 2.0f * std::sin( glm::quarter_pi<float>() ) ).epsilon( 0.01 ) );
        const glm::vec3 x = t.rotation * glm::vec3( 1.0f, 0.0f, 0.0f );
        CHECK( x.y == doctest::Approx( std::sin( glm::quarter_pi<float>() ) ).epsilon( 0.01 ) );
        CHECK( t.scale == glm::vec3( 1.0f ) );
    }
    SUBCASE( "大きさ: 主の位置からの距離も同じ割合に" )
    {
        gizmo.set_mode( editor::gizmo_mode::scale );
        drag_all( glm::vec2( 402.0f, 301.0f ), glm::vec2( 512.0f, 301.0f ) );   // 中心を右へ軸の長さ: 2 倍
        const scene::transform& t = registry.get<scene::transform>( other );
        CHECK( t.position.x == doctest::Approx( 4.0f ).epsilon( 0.01 ) );
        CHECK( t.scale.x == doctest::Approx( 2.0f ).epsilon( 0.01 ) );
    }
}
