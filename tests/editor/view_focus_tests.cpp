// 選んだものへ視点を合わせる(engine/src/editor/view_focus.h)

#include "editor/view_focus.h"
#include "ne/scene/hierarchy.h"

#include <doctest/doctest.h>

#include <glm/gtc/constants.hpp>

#include <array>
#include <cmath>

using namespace ne;

namespace
{
    bool near( const glm::vec3& a, const glm::vec3& b, float eps = 1e-3f ) { return glm::length( a - b ) < eps; }
}

TEST_CASE( "selection_bounds: 選んだものと子孫。メッシュの無いもの(読み込み中も)は位置の周りの小さな箱、何も無ければ無し" )
{
    entt::registry registry;
    const auto make = [ & ]( glm::vec3 p, entt::entity parent = entt::null ) {
        const entt::entity e = registry.create();
        registry.emplace<scene::transform>( e, scene::transform{ .position = p } );
        if( parent != entt::null )
        {
            REQUIRE( scene::set_parent( registry, e, parent, false ) );
        }
        return e;
    };
    const entt::entity a = make( glm::vec3( 0, 0, 0 ) );
    make( glm::vec3( 4, 0, 0 ), a );                      // 子(ワールドで 4, 0, 0)
    const entt::entity b = make( glm::vec3( 0, 10, 0 ) );
    registry.emplace<scene::mesh_renderer>( b );          // メッシュは読んでいない: 位置として

    const std::array<entt::entity, 1> only_a{ a };
    const auto box = editor::selection_bounds( registry, only_a );
    REQUIRE( box );
    CHECK( near( box->min, glm::vec3( -0.5f ) ) );
    CHECK( near( box->max, glm::vec3( 4.5f, 0.5f, 0.5f ) ) );

    const std::array<entt::entity, 2> both{ a, b };
    const auto all = editor::selection_bounds( registry, both );
    REQUIRE( all );
    CHECK( all->max.y == doctest::Approx( 10.5f ) );

    CHECK_FALSE( editor::selection_bounds( registry, std::span<const entt::entity>() ) );
    const entt::entity no_transform = registry.create();
    const std::array<entt::entity, 1> nothing{ no_transform };
    CHECK_FALSE( editor::selection_bounds( registry, nothing ) );
}

TEST_CASE( "focus_position: 向きを保ち、箱を包む球が画角に収まる距離で中心を正面に見る" )
{
    const editor::world_box box{ glm::vec3( -1.0f ), glm::vec3( 1.0f ) };   // 半径 √3
    const glm::quat looking_down_z( 1.0f, 0.0f, 0.0f, 0.0f );               // -Z を見る
    const float fov = glm::radians( 60.0f );
    const glm::vec3 p = editor::focus_position( looking_down_z, fov, 2.0f, box, 1.0f );
    CHECK( p.x == doctest::Approx( 0.0f ) );
    CHECK( p.y == doctest::Approx( 0.0f ) );
    CHECK( p.z == doctest::Approx( std::sqrt( 3.0f ) / std::sin( fov * 0.5f ) ) );   // 縦が狭い

    // 縦長の画面は横の画角で決まる
    const glm::vec3 tall = editor::focus_position( looking_down_z, fov, 0.5f, box, 1.0f );
    CHECK( tall.z > p.z );

    // 横を向いていても、中心は真正面
    const glm::quat side = glm::angleAxis( glm::half_pi<float>(), glm::vec3( 0, 1, 0 ) );   // -X を見る
    const glm::vec3 q = editor::focus_position( side, fov, 1.0f, editor::world_box{ glm::vec3( 4.0f ), glm::vec3( 6.0f ) }, 1.0f );
    CHECK( q.y == doctest::Approx( 5.0f ) );
    CHECK( q.z == doctest::Approx( 5.0f ) );
    CHECK( q.x > 6.0f );
}

TEST_CASE( "view_focus: 決めた時間で滑らかに動き(終わりで減速)、終わりは目標、cancel で止まる" )
{
    editor::view_focus focus;
    CHECK_FALSE( focus.update( 0.1f ) );
    focus.start( glm::vec3( 0.0f ), glm::vec3( 10.0f, 0.0f, 0.0f ), 0.2f );
    const auto first = focus.update( 0.1f );   // 半分の時間で半分より先(減速)
    REQUIRE( first );
    CHECK( first->x > 5.0f );
    CHECK( first->x < 10.0f );
    const auto last = focus.update( 0.2f );
    REQUIRE( last );
    CHECK( last->x == 10.0f );
    CHECK_FALSE( focus.active() );
    CHECK_FALSE( focus.update( 0.1f ) );

    focus.start( glm::vec3( 0.0f ), glm::vec3( 1.0f ), 1.0f );
    focus.cancel();
    CHECK_FALSE( focus.update( 0.1f ) );
}
