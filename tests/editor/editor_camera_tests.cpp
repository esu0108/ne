// エディタのシーンのカメラ(engine/src/editor/editor_camera.h)

#include "editor/editor_camera.h"

#include <doctest/doctest.h>

using namespace ne;

namespace
{
    bool near( const glm::vec3& a, const glm::vec3& b, float eps = 1e-3f ) { return glm::length( a - b ) < eps; }

    platform::input_state with_buttons( std::initializer_list<platform::mouse_button> buttons, glm::vec2 delta = glm::vec2( 0.0f ) )
    {
        platform::input_state s;
        for( const platform::mouse_button b : buttons )
        {
            s.buttons_down.set( static_cast<u8>( b ) );
        }
        s.mouse_delta = delta;
        return s;
    }

    // ホイールで寄るアニメーションが終わるまで(入力なし)
    void settle( editor::editor_camera& camera )
    {
        for( int i = 0; i < 200 && camera.animating(); ++i )
        {
            CHECK_FALSE( camera.update( {}, 0.016f, 0.01f ) );   // 続きは人の操作ではない
        }
    }

    platform::input_state& hold( platform::input_state& s, platform::key k )
    {
        s.keys_down.set( static_cast<u8>( k ) );
        return s;
    }
}

TEST_CASE( "editor_camera: WASD は右ドラッグの間だけ。右ドラッグ中のホイールは速さ" )
{
    editor::editor_camera camera = editor::editor_camera::looking_at( glm::vec3( 0, 0, 10 ), glm::vec3( 0 ) );
    CHECK( camera.distance() == doctest::Approx( 10.0f ) );
    CHECK( near( camera.pivot(), glm::vec3( 0.0f ) ) );

    platform::input_state keys;
    hold( keys, platform::key::w );
    CHECK_FALSE( camera.update( keys, 1.0f, 0.01f ) );   // 右ボタンを押していない
    CHECK( near( camera.position(), glm::vec3( 0, 0, 10 ) ) );

    platform::input_state flying = with_buttons( { platform::mouse_button::right } );
    hold( flying, platform::key::w );
    CHECK( camera.update( flying, 1.0f, 0.01f ) );
    CHECK( near( camera.position(), glm::vec3( 0, 0, 5 ) ) );   // 5 m/s

    platform::input_state wheel = with_buttons( { platform::mouse_button::right } );
    wheel.wheel = 2.0f;
    camera.update( wheel, 0.0f, 0.01f );
    CHECK( camera.speed() == doctest::Approx( 5.0f * 1.44f ) );
    CHECK( camera.since_speed_change() == 0.0f );
    CHECK( near( camera.position(), glm::vec3( 0, 0, 5 ) ) );   // 動かない
}

TEST_CASE( "editor_camera: ホイールで注視点へ寄り、Alt+左ドラッグは距離を保って回り、中ボタンは平行移動" )
{
    editor::editor_camera camera = editor::editor_camera::looking_at( glm::vec3( 0, 0, 10 ), glm::vec3( 0 ) );
    platform::input_state wheel;
    wheel.wheel = 1.0f;
    CHECK( camera.update( wheel, 0.016f, 0.01f ) );
    settle( camera );
    CHECK( camera.distance() == doctest::Approx( 8.5f ) );
    CHECK( near( camera.pivot(), glm::vec3( 0.0f ) ) );
    CHECK( near( camera.position(), glm::vec3( 0, 0, 8.5f ) ) );

    platform::input_state orbit = with_buttons( { platform::mouse_button::left }, glm::vec2( 200.0f, 0.0f ) );
    hold( orbit, platform::key::alt );
    CHECK_FALSE( camera.update( orbit, 0.016f, 0.01f, false ) );   // ギズモをつかんでいる
    CHECK( camera.update( orbit, 0.016f, 0.01f ) );
    CHECK( near( camera.pivot(), glm::vec3( 0.0f ) ) );
    CHECK( glm::length( camera.position() ) == doctest::Approx( 8.5f ) );
    CHECK( camera.position().x < -1.0f );   // 右へ動かすと左から見る

    const glm::vec3 before = camera.position();
    const glm::quat r = camera.rotation();
    platform::input_state pan = with_buttons( { platform::mouse_button::middle }, glm::vec2( 100.0f, 0.0f ) );
    CHECK( camera.update( pan, 0.016f, 0.01f ) );
    CHECK( near( camera.position() - before, -( r * glm::vec3( 1, 0, 0 ) ) * 1.0f ) );   // 100 ピクセル × 0.01 m
    CHECK( glm::length( camera.pivot() - ( r * glm::vec3( -1, 0, 0 ) ) ) < 1e-3f );   // 注視点も一緒に
}

TEST_CASE( "editor_camera: focus_on で注視点を決める" )
{
    editor::editor_camera camera = editor::editor_camera::looking_at( glm::vec3( 0, 0, 10 ), glm::vec3( 0 ) );
    camera.focus_on( glm::vec3( 3, 0, 0 ), 2.0f );
    CHECK( near( camera.pivot(), glm::vec3( 3, 0, 0 ) ) );
    CHECK( near( camera.position(), glm::vec3( 3, 0, 2 ) ) );
}

TEST_CASE( "editor_camera: ホイールで寄る・離れるのはアニメーション。途中も注視点は動かず、続けて回すと掛け足す。右ドラッグ・F でやめる" )
{
    editor::editor_camera camera = editor::editor_camera::looking_at( glm::vec3( 0, 0, 10 ), glm::vec3( 0, 1, 0 ) );
    const glm::vec3 pivot = camera.pivot();
    const float start = camera.distance();
    platform::input_state wheel;
    wheel.wheel = 2.0f;
    CHECK( camera.update( wheel, 0.016f, 0.01f ) );
    CHECK( camera.animating() );
    CHECK( camera.target_distance() == doctest::Approx( start * 0.85f * 0.85f ) );
    CHECK( camera.distance() < start );                                          // 動き始めた
    CHECK( camera.distance() > camera.target_distance() );                       // まだ途中
    CHECK( near( camera.pivot(), pivot ) );

    const float first_target = camera.target_distance();
    CHECK( camera.update( wheel, 0.016f, 0.01f ) );   // 途中でもう一度: 掛け足す
    CHECK( camera.target_distance() == doctest::Approx( first_target * 0.85f * 0.85f ) );
    settle( camera );
    CHECK_FALSE( camera.animating() );
    CHECK( camera.distance() == doctest::Approx( first_target * 0.85f * 0.85f ) );
    CHECK( near( camera.pivot(), pivot ) );

    // 離れる途中で右ドラッグ: その場でやめる
    wheel.wheel = -3.0f;
    camera.update( wheel, 0.016f, 0.01f );
    REQUIRE( camera.animating() );
    const platform::input_state flying = with_buttons( { platform::mouse_button::right } );
    camera.update( flying, 0.016f, 0.01f );
    CHECK_FALSE( camera.animating() );
    CHECK( camera.target_distance() == doctest::Approx( camera.distance() ) );

    // 寄る途中で F(focus_on): その距離にする
    wheel.wheel = 1.0f;
    camera.update( wheel, 0.016f, 0.01f );
    REQUIRE( camera.animating() );
    camera.focus_on( glm::vec3( 5, 0, 0 ), 3.0f );
    CHECK_FALSE( camera.animating() );
    CHECK( camera.distance() == doctest::Approx( 3.0f ) );

    // 最小の距離より寄らない
    wheel.wheel = 100.0f;
    camera.update( wheel, 0.016f, 0.01f );
    settle( camera );
    CHECK( camera.distance() == doctest::Approx( editor::editor_camera_options{}.min_distance ) );
}
