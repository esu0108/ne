#include "ne/platform/input.h"

#include <doctest/doctest.h>

#include <atomic>
#include <thread>

using namespace ne;
using platform::key;
using platform::mouse_button;

TEST_CASE( "押しているキーは残り、押した瞬間・移動量・ホイールは読むたびに 0 に戻る" )
{
    platform::input_accumulator input;
    input.key_changed( 'W', true );
    input.key_changed( 'W', true );   // 押し続けたときの繰り返し
    input.button_changed( mouse_button::right, true );
    input.mouse_moved( { 3.0f, -2.0f } );
    input.mouse_moved( { 1.0f, 5.0f } );
    input.wheel_rotated( 1.0f );

    const platform::input_state first = input.read();
    CHECK( first.down( key::w ) );
    CHECK( first.pressed( key::w ) );
    CHECK( first.down( mouse_button::right ) );
    CHECK( first.pressed( mouse_button::right ) );
    CHECK( first.mouse_delta == glm::vec2( 4.0f, 3.0f ) );
    CHECK( first.wheel == 1.0f );

    const platform::input_state second = input.read();
    CHECK( second.down( key::w ) );
    CHECK_FALSE( second.pressed( key::w ) );
    CHECK( second.down( mouse_button::right ) );
    CHECK_FALSE( second.pressed( mouse_button::right ) );
    CHECK( second.mouse_delta == glm::vec2( 0.0f ) );
    CHECK( second.wheel == 0.0f );

    input.key_changed( 'W', false );
    CHECK_FALSE( input.read().down( key::w ) );
}

TEST_CASE( "ファイルのドロップは落とした順に届き、読むたびに空に戻る。空のドロップは無視する" )
{
    platform::input_accumulator input;
    input.files_dropped( { .paths = { "C:/a/box.gltf", "C:/a/tex.png" }, .position = glm::vec2( 10.0f, 20.0f ) } );
    input.files_dropped( {} );
    input.files_dropped( { .paths = { "C:/b/song.ogg" }, .position = glm::vec2( 1.0f ) } );

    const platform::input_state first = input.read();
    REQUIRE( first.file_drops.size() == 2 );
    CHECK( first.file_drops[ 0 ].paths.size() == 2 );
    CHECK( first.file_drops[ 0 ].paths[ 1 ] == std::filesystem::path( "C:/a/tex.png" ) );
    CHECK( first.file_drops[ 0 ].position == glm::vec2( 10.0f, 20.0f ) );
    CHECK( first.file_drops[ 1 ].paths[ 0 ] == std::filesystem::path( "C:/b/song.ogg" ) );
    CHECK( input.read().file_drops.empty() );
}

TEST_CASE( "読む前に押して離したキーも、押した瞬間として届く" )
{
    platform::input_accumulator input;
    input.key_changed( static_cast<u8>( key::space ), true );
    input.key_changed( static_cast<u8>( key::space ), false );
    const platform::input_state state = input.read();
    CHECK( state.pressed( key::space ) );
    CHECK_FALSE( state.down( key::space ) );
}

TEST_CASE( "フォーカスを失うと押しているものを離し、キャプチャを失うとボタンだけを離す" )
{
    platform::input_accumulator input;
    input.key_changed( 'A', true );
    input.button_changed( mouse_button::left, true );

    input.release_buttons();
    platform::input_state state = input.read();
    CHECK( state.down( key::a ) );
    CHECK_FALSE( state.down( mouse_button::left ) );

    input.button_changed( mouse_button::left, true );
    input.release_all();
    state = input.read();
    CHECK_FALSE( state.down( key::a ) );
    CHECK_FALSE( state.down( mouse_button::left ) );
}

TEST_CASE( "書き込みと読み出しを別のスレッドから同時に行っても、移動量を取りこぼさない" )
{
    platform::input_accumulator input;
    constexpr int moves = 20000;
    std::thread writer( [ & ] {
        for( int i = 0; i < moves; ++i )
        {
            input.mouse_moved( { 1.0f, 0.0f } );
            input.key_changed( 'W', ( i & 1 ) == 0 );
        }
    } );
    std::atomic<bool> written = false;
    float total = 0.0f;
    std::thread watcher( [ & ] {
        writer.join();
        written = true;
    } );
    while( !written )   // 書いている間も読む(書き込みと同時の読み出しを確認する)
    {
        total += input.read().mouse_delta.x;
    }
    watcher.join();
    total += input.read().mouse_delta.x;   // 終わった後の残り
    CHECK( total == static_cast<float>( moves ) );
}

TEST_CASE( "ボタンのイベントは起きた順に、そのときの位置で並ぶ。キャプチャを失うと離したイベントを足す" )
{
    platform::input_accumulator input;
    input.cursor_moved( { 10.0f, 20.0f } );
    input.button_changed( mouse_button::left, true, { 11.0f, 21.0f } );
    input.button_changed( mouse_button::left, false, { 30.0f, 40.0f } );   // 同じフレームで押して離した
    input.button_changed( mouse_button::right, true );
    input.wheel_rotated_horizontal( -1.0f );

    const platform::input_state state = input.read();
    REQUIRE( state.pointer_events.size() == 3 );
    CHECK( state.pointer_events[ 0 ].down );
    CHECK( state.pointer_events[ 0 ].position == glm::vec2( 11.0f, 21.0f ) );
    CHECK_FALSE( state.pointer_events[ 1 ].down );
    CHECK( state.pointer_events[ 1 ].position == glm::vec2( 30.0f, 40.0f ) );
    CHECK( state.pointer_events[ 2 ].button == mouse_button::right );
    CHECK( state.pointer_events[ 2 ].position == glm::vec2( 30.0f, 40.0f ) );
    CHECK( state.cursor == glm::vec2( 30.0f, 40.0f ) );
    CHECK( state.cursor_inside );
    CHECK( state.wheel_horizontal == -1.0f );

    input.release_buttons();   // 右を押したまま
    input.cursor_left();
    const platform::input_state after = input.read();
    REQUIRE( after.pointer_events.size() == 1 );
    CHECK( after.pointer_events[ 0 ].button == mouse_button::right );
    CHECK_FALSE( after.pointer_events[ 0 ].down );
    CHECK_FALSE( after.cursor_inside );
    CHECK( input.read().pointer_events.empty() );
}

TEST_CASE( "ゲームパッド: 押した・離したボタンは読むまで積み上がり、外れると全部離す。遊びは 0〜1 に引き伸ばす" )
{
    using platform::gamepad_button;
    platform::gamepad_accumulator pads;
    platform::gamepad_reading r;
    r.connected = true;
    r.buttons = static_cast<u16>( gamepad_button::a );
    pads.set( 1, r );
    r.buttons = 0;
    pads.set( 1, r );   // 読む前に押して離した
    r.buttons = static_cast<u16>( gamepad_button::dpad_up );
    r.left_stick = { 0.5f, 0.0f };
    pads.set( 1, r );

    platform::gamepad_states states = pads.read();
    CHECK_FALSE( states[ 0 ].connected );
    CHECK( states[ 1 ].connected );
    CHECK( states[ 1 ].pressed( gamepad_button::a ) );
    CHECK( states[ 1 ].released( gamepad_button::a ) );
    CHECK_FALSE( states[ 1 ].down( gamepad_button::a ) );
    CHECK( states[ 1 ].down( gamepad_button::dpad_up ) );
    CHECK( states[ 1 ].left_stick.x == 0.5f );

    states = pads.read();
    CHECK_FALSE( states[ 1 ].pressed( gamepad_button::dpad_up ) );   // 読んだら消える
    CHECK( states[ 1 ].down( gamepad_button::dpad_up ) );

    pads.set( 1, {} );   // 外れた
    states = pads.read();
    CHECK_FALSE( states[ 1 ].connected );
    CHECK( states[ 1 ].released( gamepad_button::dpad_up ) );
    CHECK( states[ 1 ].left_stick == glm::vec2( 0.0f ) );

    CHECK( platform::apply_stick_deadzone( { 0.2f, 0.0f }, 0.25f ) == glm::vec2( 0.0f ) );
    CHECK( platform::apply_stick_deadzone( { 0.0f, 1.0f }, 0.25f ).y == doctest::Approx( 1.0f ) );
    CHECK( platform::apply_stick_deadzone( { 0.625f, 0.0f }, 0.25f ).x == doctest::Approx( 0.5f ) );
    CHECK( platform::apply_trigger_threshold( 0.1f, 0.12f ) == 0.0f );
    CHECK( platform::apply_trigger_threshold( 0.56f, 0.12f ) == doctest::Approx( 0.5f ) );
}
