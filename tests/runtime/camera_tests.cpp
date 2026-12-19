#include "ne/app/camera_input.h"
#include "ne/scene/camera.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/hierarchy.h"
#include "ne/scene/scene_file.h"
#include "ne/platform/input_map.h"
#include "ne/scene/scene.h"

#include <doctest/doctest.h>

#include <glm/gtc/matrix_transform.hpp>

using namespace ne;
using platform::key;

namespace
{
    platform::input_state keys( std::initializer_list<key> pressed )
    {
        platform::input_state input;
        for( const key k : pressed )
        {
            input.keys_down[ static_cast<u8>( k ) ] = true;
        }
        return input;
    }

    bool near( const glm::vec3& a, const glm::vec3& b, float epsilon = 1e-4f )
    {
        return glm::all( glm::lessThan( glm::abs( a - b ), glm::vec3( epsilon ) ) );
    }

    struct camera_fixture
    {
        scene::scene world;
        entt::entity camera = world.registry().create();

        camera_fixture()
        {
            world.registry().emplace<scene::transform>( camera );
            world.registry().emplace<scene::camera>( camera );
            world.registry().emplace<scene::fly_camera>( camera );
        }

        scene::transform& t() { return world.registry().get<scene::transform>( camera ); }
        scene::fly_camera& fly() { return world.registry().get<scene::fly_camera>( camera ); }
        void update( const platform::input_state& input, float dt )
        {
            scene::update_fly_cameras( world.registry(), app::fly_camera_input_from( input ), dt );
        }
    };
}

TEST_CASE( "ビュー行列は transform の逆で、カメラは -Z を向く" )
{
    scene::transform t;
    t.position = glm::vec3( 1.0f, 2.0f, 3.0f );
    t.rotation = glm::angleAxis( 0.7f, glm::normalize( glm::vec3( 1.0f, 2.0f, 0.5f ) ) );
    t.scale = glm::vec3( 3.0f );   // 無視される
    const glm::mat4 view = scene::view_matrix( t );
    const glm::mat4 rigid = glm::translate( glm::mat4( 1.0f ), t.position ) * glm::mat4_cast( t.rotation );
    const glm::mat4 identity = view * rigid;
    for( int c = 0; c < 4; ++c )
    {
        CHECK( near( glm::vec3( identity[ c ] ), glm::vec3( glm::mat4( 1.0f )[ c ] ) ) );
    }
}

TEST_CASE( "looking_at の向きは、目標の方向を向く" )
{
    const glm::vec3 eye( 0.0f, 22.0f, 30.0f );
    const glm::vec3 target( 0.0f, -2.0f, 0.0f );
    const scene::fly_camera fly = scene::fly_camera::looking_at( eye, target );
    CHECK( near( fly.rotation() * glm::vec3( 0.0f, 0.0f, -1.0f ), glm::normalize( target - eye ) ) );

    const scene::fly_camera side = scene::fly_camera::looking_at( glm::vec3( 0.0f ), glm::vec3( 1.0f, 0.0f, 0.0f ) );
    CHECK( near( side.rotation() * glm::vec3( 0.0f, 0.0f, -1.0f ), glm::vec3( 1.0f, 0.0f, 0.0f ) ) );
}

TEST_CASE_FIXTURE( camera_fixture, "W は向いている方向へ、E はワールドの上へ、移動の速さ × 時間だけ進む" )
{
    fly().yaw = glm::radians( 90.0f );   // -X を向く
    fly().move_speed = 2.0f;
    update( keys( { key::w } ), 0.5f );
    CHECK( near( t().position, glm::vec3( -1.0f, 0.0f, 0.0f ) ) );

    fly().pitch = glm::radians( 45.0f );
    t().position = glm::vec3( 0.0f );
    update( keys( { key::e } ), 1.0f );
    CHECK( near( t().position, glm::vec3( 0.0f, 2.0f, 0.0f ) ) );   // 上を向いていても E はワールドの上

    t().position = glm::vec3( 0.0f );
    update( keys( { key::w, key::d } ), 1.0f );
    CHECK( glm::length( t().position ) == doctest::Approx( 2.0f ) );   // 斜めでも速くならない

    t().position = glm::vec3( 0.0f );
    update( keys( { key::w, key::s, key::shift } ), 1.0f );
    CHECK( near( t().position, glm::vec3( 0.0f ) ) );
}

TEST_CASE_FIXTURE( camera_fixture, "右ボタンを押している間だけマウスで向きが変わり、pitch は真上の手前で止まる" )
{
    platform::input_state input;
    input.mouse_delta = glm::vec2( 100.0f, -1000000.0f );
    update( input, 0.016f );
    CHECK( fly().yaw == 0.0f );

    input.buttons_down[ static_cast<u8>( platform::mouse_button::right ) ] = true;
    update( input, 0.016f );
    CHECK( fly().yaw == doctest::Approx( -100.0f * fly().look_sensitivity ) );   // 右へ動かすと右を向く(yaw が減る)
    CHECK( fly().pitch == doctest::Approx( glm::radians( 89.0f ) ) );
    CHECK( near( t().rotation * glm::vec3( 0, 0, -1 ), fly().rotation() * glm::vec3( 0, 0, -1 ) ) );
}

TEST_CASE_FIXTURE( camera_fixture, "ホイールで移動の速さが変わる" )
{
    platform::input_state input;
    input.wheel = 2.0f;
    update( input, 0.0f );
    CHECK( fly().move_speed == doctest::Approx( 5.0f * 1.2f * 1.2f ) );
    input.wheel = -1000.0f;
    update( input, 0.0f );
    CHECK( fly().move_speed == doctest::Approx( 0.1f ) );
}

TEST_CASE_FIXTURE( camera_fixture, "カメラ(mesh_renderer を持たないもの)を動かしても、シーンの差分にならない" )
{
    (void)world.extract_changes();
    update( keys( { key::w } ), 1.0f );
    CHECK( t().position != glm::vec3( 0.0f ) );
    CHECK_FALSE( world.has_changes() );
    world.registry().destroy( camera );
    CHECK_FALSE( world.has_changes() );
}

TEST_CASE( "fly_camera_input_from: 右ドラッグの間だけ向きを変え、W A S D / E Q / Shift / ホイールを操作の量にする" )
{
    platform::input_state input = keys( { key::w, key::d, key::e, key::shift } );
    input.mouse_delta = glm::vec2( 12.0f, -5.0f );
    input.wheel = 2.0f;
    scene::fly_camera_input moved = app::fly_camera_input_from( input );
    CHECK( moved.look == glm::vec2( 0.0f ) );   // 右ボタンを押していない
    CHECK( moved.move == glm::vec3( 1.0f, 1.0f, -1.0f ) );
    CHECK( moved.speed_steps == 2.0f );
    CHECK( moved.fast );

    input.buttons_down[ static_cast<u8>( platform::mouse_button::right ) ] = true;
    moved = app::fly_camera_input_from( input );
    CHECK( moved.look == glm::vec2( 12.0f, -5.0f ) );

    const scene::fly_camera_input still = app::fly_camera_input_from( keys( { key::a, key::d, key::q } ) );   // 逆のキーは打ち消す
    CHECK( still.move == glm::vec3( 0.0f, -1.0f, 0.0f ) );
    CHECK( !still.fast );
}

TEST_CASE_FIXTURE( camera_fixture, "update_fly_cameras は操作の量だけで動く(入力のデバイスを知らない)" )
{
    fly().move_speed = 2.0f;
    scene::update_fly_cameras( world.registry(), { .look = glm::vec2( 100.0f, 0.0f ), .move = glm::vec3( 0.0f, 0.0f, -1.0f ) }, 0.5f );
    CHECK( fly().yaw == doctest::Approx( -100.0f * fly().look_sensitivity ) );
    CHECK( near( t().position, fly().rotation() * glm::vec3( 0.0f, 0.0f, -1.0f ) ) );
}

TEST_CASE( "move_fly_camera: エンティティでないカメラも同じに動き、動かなければ false" )
{
    scene::fly_camera fly;
    fly.move_speed = 2.0f;
    scene::transform t;
    CHECK_FALSE( scene::move_fly_camera( fly, t, {}, 0.5f ) );
    CHECK( scene::move_fly_camera( fly, t, { .look = glm::vec2( 100.0f, 0.0f ), .move = glm::vec3( 0.0f, 0.0f, -1.0f ) }, 0.5f ) );
    CHECK( fly.yaw == doctest::Approx( -100.0f * fly.look_sensitivity ) );
    CHECK( t.rotation == fly.rotation() );
    CHECK( glm::length( t.position - fly.rotation() * glm::vec3( 0.0f, 0.0f, -1.0f ) ) < 1e-5f );
}

// --- 三人称のカメラ ---

namespace
{
    // 原点の物を、yaw 0・pitch 0・距離 4 で見る(見る点は高さ 1.5、カメラは +Z 側)
    scene::third_person_camera level_camera()
    {
        scene::third_person_camera c;
        c.pitch = 0.0f;
        return c;
    }
}

TEST_CASE( "move_third_person_camera: 見る点の後ろ distance に置いて見る点を向き、回す・ズームは範囲で止まる" )
{
    scene::third_person_camera c = level_camera();
    scene::transform t;
    CHECK( scene::move_third_person_camera( c, t, glm::vec3( 0.0f ), {}, 0.016f ) );
    CHECK( near( t.position, glm::vec3( 0.0f, 1.5f, 4.0f ) ) );
    CHECK( near( t.rotation * glm::vec3( 0.0f, 0.0f, -1.0f ), glm::vec3( 0.0f, 0.0f, -1.0f ) ) );   // 見る点を向く
    CHECK_FALSE( scene::move_third_person_camera( c, t, glm::vec3( 0.0f ), {}, 0.016f ) );   // 何も変わらない

    // 右へ 90° 回す(マウスを右へ)と、カメラは見る点の -X 側から +X を向く
    scene::move_third_person_camera( c, t, glm::vec3( 0.0f ), { .look = glm::vec2( glm::radians( 90.0f ) / c.look_sensitivity, 0.0f ) }, 0.016f );
    CHECK( near( t.position, glm::vec3( -4.0f, 1.5f, 0.0f ), 1e-3f ) );
    // 上下は範囲で止まり、見下ろすとカメラは上がる
    scene::move_third_person_camera( c, t, glm::vec3( 0.0f ), { .turn = glm::vec2( 0.0f, -1.0f ) }, 100.0f );
    CHECK( c.pitch == doctest::Approx( c.min_pitch ) );
    CHECK( t.position.y > 1.5f );
    scene::move_third_person_camera( c, t, glm::vec3( 0.0f ), { .zoom = 100.0f }, 0.016f );
    CHECK( c.distance == doctest::Approx( c.min_distance ) );
    scene::move_third_person_camera( c, t, glm::vec3( 0.0f ), { .zoom = -100.0f }, 0.016f );
    CHECK( c.distance == doctest::Approx( c.max_distance ) );
}

TEST_CASE( "move_third_person_camera: 肩のずれは右へ、follow_sharpness があれば見る点は遅れて追う" )
{
    scene::third_person_camera c = level_camera();
    c.shoulder_offset = 0.5f;
    c.follow_sharpness = 5.0f;
    scene::transform t;
    scene::move_third_person_camera( c, t, glm::vec3( 0.0f ), {}, 0.016f );
    CHECK( near( t.position, glm::vec3( 0.5f, 1.5f, 4.0f ) ) );   // 初めはすぐその場所
    scene::move_third_person_camera( c, t, glm::vec3( 10.0f, 0.0f, 0.0f ), {}, 0.1f );
    CHECK( c.focus.x == doctest::Approx( 10.0f * ( 1.0f - std::exp( -0.5f ) ) ) );
    for( int i = 0; i < 200; ++i )
    {
        scene::move_third_person_camera( c, t, glm::vec3( 10.0f, 0.0f, 0.0f ), {}, 0.1f );
    }
    CHECK( near( t.position, glm::vec3( 10.5f, 1.5f, 4.0f ), 1e-3f ) );
}

TEST_CASE( "move_third_person_camera: 間に物があればすぐ寄り、無くなれば滑らかに戻る。追うものには当たらない" )
{
    scene::third_person_camera c = level_camera();
    c.target = entt::entity{ 7 };
    float open = 0.25f;   // 進める割合
    entt::entity ignored = entt::null;
    float radius = 0.0f;
    const scene::camera_obstruction wall = [ & ]( const glm::vec3&, const glm::vec3&, float r, entt::entity ignore ) {
        ignored = ignore;
        radius = r;
        return open;
    };
    scene::transform t;
    scene::move_third_person_camera( c, t, glm::vec3( 0.0f ), {}, 0.016f, wall );
    CHECK( t.position.z == doctest::Approx( 1.0f ) );   // 4 × 0.25
    CHECK( ignored == c.target );
    CHECK( radius == doctest::Approx( c.collision_radius ) );
    open = 1.0f;
    scene::move_third_person_camera( c, t, glm::vec3( 0.0f ), {}, 0.1f, wall );
    CHECK( t.position.z > 1.0f );
    CHECK( t.position.z < 4.0f );   // 一度には戻らない
    for( int i = 0; i < 100; ++i )
    {
        scene::move_third_person_camera( c, t, glm::vec3( 0.0f ), {}, 0.1f, wall );
    }
    CHECK( t.position.z == doctest::Approx( 4.0f ) );
    c.avoid_obstacles = false;
    open = 0.0f;
    scene::move_third_person_camera( c, t, glm::vec3( 0.0f ), {}, 0.1f, wall );
    CHECK( t.position.z == doctest::Approx( 4.0f ) );
}

TEST_CASE( "camera_relative_move: カメラの水平の向きで、前・右にする(斜めは長さ 1)" )
{
    scene::third_person_camera c = level_camera();
    CHECK( near( scene::camera_relative_move( c, glm::vec2( 0.0f, 1.0f ) ), glm::vec3( 0.0f, 0.0f, -1.0f ) ) );
    CHECK( near( scene::camera_relative_move( c, glm::vec2( 1.0f, 0.0f ) ), glm::vec3( 1.0f, 0.0f, 0.0f ) ) );
    c.yaw = glm::radians( 90.0f );   // 左(-X)を向く
    c.pitch = glm::radians( -40.0f );   // 見下ろしても水平
    CHECK( near( scene::camera_relative_move( c, glm::vec2( 0.0f, 1.0f ) ), glm::vec3( -1.0f, 0.0f, 0.0f ) ) );
    CHECK( glm::length( scene::camera_relative_move( c, glm::vec2( 1.0f, 1.0f ) ) ) == doctest::Approx( 1.0f ) );
}

TEST_CASE_FIXTURE( camera_fixture, "update_third_person_cameras: 追うもの(子でもワールドの位置)を追い、親のあるカメラは親から見た位置にする。いなければ動かない" )
{
    entt::registry& registry = world.registry();
    const entt::entity body = registry.create();
    registry.emplace<scene::transform>( body ).position = glm::vec3( 10.0f, 0.0f, 0.0f );
    const entt::entity hips = registry.create();
    registry.emplace<scene::transform>( hips ).position = glm::vec3( 0.0f, 1.0f, 0.0f );
    scene::set_parent( registry, hips, body, false );   // ローカルの位置のまま

    const entt::entity rig = registry.create();
    registry.emplace<scene::transform>( rig ).position = glm::vec3( 0.0f, 5.0f, 0.0f );
    const entt::entity eye = registry.create();
    registry.emplace<scene::transform>( eye );
    registry.emplace<scene::camera>( eye );
    scene::third_person_camera follow = level_camera();
    follow.target = hips;
    registry.emplace<scene::third_person_camera>( eye, follow );
    scene::set_parent( registry, eye, rig, false );

    scene::update_third_person_cameras( registry, {}, 0.016f );
    CHECK( near( registry.get<scene::transform>( eye ).position, glm::vec3( 10.0f, 2.5f - 5.0f, 4.0f ) ) );   // ワールド (10, 2.5, 4)
    CHECK( near( glm::vec3( scene::world_matrix( registry, eye )[ 3 ] ), glm::vec3( 10.0f, 2.5f, 4.0f ) ) );

    registry.destroy( hips );
    const glm::vec3 before = registry.get<scene::transform>( eye ).position;
    scene::update_third_person_cameras( registry, { .look = glm::vec2( 100.0f, 0.0f ) }, 0.016f );
    CHECK( registry.get<scene::transform>( eye ).position == before );
    CHECK_FALSE( registry.get<scene::third_person_camera>( eye ).tracking );
}

TEST_CASE( "third_person_camera_input_from: camera_look・camera_turn・camera_zoom のアクションから作る" )
{
    platform::input_actions actions;
    actions.set_bindings( platform::parse_input_map( "camera_look mouse.delta\ncamera_turn pad.right_stick\ncamera_zoom mouse.wheel\n" ).bindings );
    platform::input_state input;
    input.mouse_delta = glm::vec2( 3.0f, -2.0f );
    input.wheel = 1.0f;
    actions.update( input, {} );
    const scene::third_person_camera_input made = app::third_person_camera_input_from( actions );
    CHECK( made.look == glm::vec2( 3.0f, -2.0f ) );
    CHECK( made.turn == glm::vec2( 0.0f ) );
    CHECK( made.zoom == doctest::Approx( 1.0f ) );
}

TEST_CASE( "third_person_camera: 設定はシーンのファイルに保存し、動かしている間の状態は保存しない" )
{
    scene::component_registry components;
    scene::register_components( components );
    entt::registry registry;
    const entt::entity body = registry.create();
    registry.emplace<scene::transform>( body );
    const entt::entity eye = registry.create();
    registry.emplace<scene::transform>( eye );
    scene::third_person_camera c;
    c.target = body;
    c.distance = 6.0f;
    c.tracking = true;
    registry.emplace<scene::third_person_camera>( eye, c );
    const std::string text = scene::save_scene( registry, components );
    CHECK( text.find( "\"tracking\"" ) == std::string::npos );

    entt::registry loaded;
    const auto read = scene::load_scene( text, loaded, components );
    REQUIRE( read );
    CHECK( read->warnings.empty() );
    const scene::third_person_camera& back = loaded.get<scene::third_person_camera>( read->entities[ 1 ] );
    CHECK( back.distance == doctest::Approx( 6.0f ) );
    CHECK( back.target == read->entities[ 0 ] );
    CHECK_FALSE( back.tracking );
}

TEST_CASE( "strategy_camera: 見る点を斜め上から見下ろし、動かす・回す・近づける" )
{
    scene::strategy_camera view;
    view.focus = glm::vec3( 100.0f, 0.0f, 200.0f );
    view.yaw = 0.0f;
    view.pitch = glm::radians( -45.0f );
    view.distance = 100.0f;
    view.sharpness = 0.0f;   // すぐ追いつく
    scene::transform t;
    CHECK( scene::move_strategy_camera( view, t, {}, 0.016f, glm::radians( 60.0f ) ) );
    // yaw 0 で -Z を向くので、カメラは見る点の +Z 側の上
    CHECK( near( t.position, glm::vec3( 100.0f, 100.0f * std::sin( glm::radians( 45.0f ) ), 200.0f + 100.0f * std::cos( glm::radians( 45.0f ) ) ), 1e-3f ) );
    CHECK( near( t.rotation * glm::vec3( 0.0f, 0.0f, -1.0f ), glm::normalize( view.focus - t.position ), 1e-4f ) );   // 見る点を向く

    // 奥へ動かす: 距離 × pan_speed × 秒 だけ -Z へ
    scene::move_strategy_camera( view, t, { .pan = glm::vec2( 0.0f, 1.0f ) }, 0.5f, glm::radians( 60.0f ) );
    CHECK( view.focus.z == doctest::Approx( 200.0f - 100.0f * view.pan_speed * 0.5f ) );
    CHECK( view.focus.x == doctest::Approx( 100.0f ) );

    // 寄る(段数ぶん zoom_step で割る)。範囲に収める
    scene::move_strategy_camera( view, t, { .zoom = 2.0f }, 0.016f, glm::radians( 60.0f ) );
    CHECK( view.distance == doctest::Approx( 100.0f / ( view.zoom_step * view.zoom_step ) ) );
    scene::move_strategy_camera( view, t, { .zoom = -100.0f }, 0.016f, glm::radians( 60.0f ) );
    CHECK( view.distance == doctest::Approx( view.max_distance ) );

    // 回す(キーで正なら右回り = yaw が減る)。pitch は範囲に収める
    const float yaw = view.yaw;
    scene::move_strategy_camera( view, t, { .rotate = 1.0f }, 0.5f, glm::radians( 60.0f ) );
    CHECK( view.yaw == doctest::Approx( yaw - view.rotate_speed * 0.5f ) );
    scene::move_strategy_camera( view, t, { .look = glm::vec2( 0.0f, -100000.0f ) }, 0.016f, glm::radians( 60.0f ) );
    CHECK( view.pitch == doctest::Approx( view.max_pitch ) );
}

TEST_CASE( "strategy_camera: 地面をつかんで動かす量は見えている広さに合い、見る点は範囲と地面の高さに合う" )
{
    scene::strategy_camera view;
    view.pitch = glm::radians( -90.0f + 1e-3f );   // ほぼ真上から
    view.min_pitch = glm::radians( -90.0f );
    view.distance = 100.0f;
    view.sharpness = 0.0f;
    scene::transform t;
    // 画面の高さ(1000 ピクセル)分を右へドラッグ: 見えている高さ(2 × 100 × tan 30°)分、見る点は左(-X)へ
    scene::move_strategy_camera( view, t, { .drag = glm::vec2( 1000.0f, 0.0f ), .viewport_height = 1000.0f }, 0.016f, glm::radians( 60.0f ) );
    CHECK( view.focus.x == doctest::Approx( -2.0f * 100.0f * std::tan( glm::radians( 30.0f ) ) ).epsilon( 1e-3 ) );

    // 範囲の外へは出ない。見る点の高さは地面に合い、カメラは地面より clearance 上
    view.bounds_min = glm::vec2( -50.0f );
    view.bounds_max = glm::vec2( 50.0f );
    view.pitch = glm::radians( -10.0f );
    const scene::strategy_camera_ground hill = []( glm::vec2 xz ) { return xz.y > 0.0f ? 300.0f : 20.0f; };   // 手前(+Z)は高い崖
    scene::move_strategy_camera( view, t, { .pan = glm::vec2( -1.0f, 0.0f ) }, 10.0f, glm::radians( 60.0f ), hill );
    CHECK( view.focus.x == doctest::Approx( -50.0f ) );
    CHECK( view.focus.y == doctest::Approx( 20.0f ) );
    CHECK( t.position.y >= doctest::Approx( 300.0f + view.clearance ) );   // カメラの下は崖
    CHECK( near( t.rotation * glm::vec3( 0.0f, 0.0f, -1.0f ), glm::normalize( view.focus - t.position ), 1e-4f ) );
}

TEST_CASE( "strategy_camera: 滑らかに追いつき、エンティティを動かし、設定はシーンのファイルに保存する" )
{
    entt::registry registry;
    const entt::entity eye = registry.create();
    registry.emplace<scene::transform>( eye );
    registry.emplace<scene::camera>( eye );
    scene::strategy_camera view;
    view.distance = 200.0f;
    registry.emplace<scene::strategy_camera>( eye, view );
    scene::update_strategy_cameras( registry, {}, 0.016f );
    CHECK( registry.get<scene::strategy_camera>( eye ).tracking );
    const glm::vec3 first = registry.get<scene::transform>( eye ).position;
    CHECK( glm::length( first ) == doctest::Approx( 200.0f ) );
    // 寄る: 距離の目標はすぐ変わり、カメラは少しずつ寄る
    scene::update_strategy_cameras( registry, { .zoom = 1.0f }, 0.016f );
    const auto& moved = registry.get<scene::strategy_camera>( eye );
    CHECK( moved.distance == doctest::Approx( 200.0f / moved.zoom_step ) );
    CHECK( moved.current_distance < 200.0f );
    CHECK( moved.current_distance > moved.distance );

    scene::component_registry components;
    scene::register_components( components );
    const std::string text = scene::save_scene( registry, components );
    CHECK( text.find( "\"strategy_camera\"" ) != std::string::npos );
    CHECK( text.find( "\"current_distance\"" ) == std::string::npos );
}

TEST_CASE( "strategy_camera_input_from: 押している間だけマウスで回す・地面をつかむ" )
{
    platform::input_actions actions;
    actions.set_bindings( platform::parse_input_map( "camera_pan key.d +x\ncamera_pan key.w +y\ncamera_rotate key.e\ncamera_look mouse.delta\n"
                                                     "camera_orbit mouse.right\ncamera_drag mouse.middle\ncamera_zoom mouse.wheel\n" )
                              .bindings );
    platform::input_state input = keys( { key::d, key::w, key::e } );
    input.mouse_delta = glm::vec2( 4.0f, 2.0f );
    input.wheel = -1.0f;
    actions.update( input, {} );
    scene::strategy_camera_input made = app::strategy_camera_input_from( actions, 720.0f );
    CHECK( made.pan == glm::vec2( 1.0f, 1.0f ) * ( 1.0f / std::sqrt( 2.0f ) ) );
    CHECK( made.rotate == doctest::Approx( 1.0f ) );
    CHECK( made.zoom == doctest::Approx( -1.0f ) );
    CHECK( made.look == glm::vec2( 0.0f ) );   // どのボタンも押していない
    CHECK( made.drag == glm::vec2( 0.0f ) );
    CHECK( made.viewport_height == 720.0f );

    input.buttons_down[ static_cast<u8>( platform::mouse_button::right ) ] = true;
    actions.update( input, {} );
    made = app::strategy_camera_input_from( actions, 720.0f );
    CHECK( made.look == glm::vec2( 4.0f, 2.0f ) );
    input.buttons_down[ static_cast<u8>( platform::mouse_button::middle ) ] = true;
    actions.update( input, {} );
    made = app::strategy_camera_input_from( actions, 720.0f );
    CHECK( made.drag == glm::vec2( 4.0f, 2.0f ) );   // つかむほうが先
    CHECK( made.look == glm::vec2( 0.0f ) );
}
