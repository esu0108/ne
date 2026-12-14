#include "ne/app/input_focus.h"
#include "ne/ui/immediate.h"
#include "ne/ui/world_ui.h"
#include "support/fake_window.h"
#include "support/pointer_input.h"

#include <doctest/doctest.h>

#include <memory>

using namespace ne;

namespace
{
    static_assert( app::input_layer<ui::immediate> );
    static_assert( app::input_layer<ui::world_ui> );
    static_assert( app::input_layer<ui::interaction> );   // 画面の UI(document)はそのまま frame.focus.add() できる

    struct fake_layer
    {
        bool pointer = false;
        bool keyboard = false;
        platform::cursor_shape shape = platform::cursor_shape::arrow;
        std::optional<ui::rect> caret;
        bool committed = false;

        bool wants_pointer() const noexcept { return pointer; }
        bool wants_keyboard() const noexcept { return keyboard; }
        platform::cursor_shape cursor() const noexcept { return shape; }
        std::optional<ui::rect> text_input_area() const noexcept { return caret; }
        bool committed_composition() const noexcept { return committed; }
    };

    platform::input_state busy_input()
    {
        platform::input_state input = test::press_at( glm::vec2( 10.0f ) );
        input.keys_down.set( static_cast<u8>( platform::key::w ) );
        input.keys_pressed.set( static_cast<u8>( platform::key::f1 ) );
        input.mouse_delta = glm::vec2( 3.0f, 4.0f );
        input.wheel = 1.0f;
        input.text_events.push_back( { .text = "a" } );
        input.file_drops.push_back( { .paths = { "a.gltf" }, .position = glm::vec2( 5.0f ) } );
        return input;
    }

    std::unique_ptr<platform::window> make_window() { return platform::window::create( { .width = 320, .height = 240 } ).value(); }
}

TEST_CASE( "app::input_focus: 先に add() したレイヤーがポインタとキーボードを取り、ゲームにはその分を消した入力を渡す" )
{
    const platform::input_state input = busy_input();
    app::input_focus focus;

    SUBCASE( "どのレイヤーも使わなければ、入力はそのまま" )
    {
        focus.begin_frame( input );
        const fake_layer idle;
        focus.add( idle );
        CHECK( focus.pointer_free() );
        CHECK( focus.keyboard_free() );
        const platform::input_state game = focus.game_input();
        CHECK( game.down( platform::mouse_button::left ) );
        CHECK( game.pressed( platform::key::f1 ) );
        CHECK( game.mouse_delta == glm::vec2( 3.0f, 4.0f ) );
        CHECK( game.text_events.size() == 1 );
        CHECK( game.file_drops.size() == 1 );
    }
    SUBCASE( "ポインタを取られたら、ボタン・移動量・ホイール・ファイルのドロップを消す(キーは残る)" )
    {
        focus.begin_frame( input );
        const fake_layer top{ .pointer = true };
        focus.add( top );
        CHECK_FALSE( focus.pointer_free() );
        CHECK( focus.keyboard_free() );
        const platform::input_state game = focus.game_input();
        CHECK_FALSE( game.down( platform::mouse_button::left ) );
        CHECK( game.pointer_events.empty() );
        CHECK( game.mouse_delta == glm::vec2( 0.0f ) );
        CHECK( game.wheel == 0.0f );
        CHECK( game.file_drops.empty() );
        CHECK( game.cursor == glm::vec2( 10.0f ) );
        CHECK( game.down( platform::key::w ) );
    }
    SUBCASE( "キーボードを取られたら、キーと文字を消す" )
    {
        focus.begin_frame( input );
        const fake_layer field{ .keyboard = true };
        focus.add( field );
        const platform::input_state game = focus.game_input();
        CHECK_FALSE( game.down( platform::key::w ) );
        CHECK_FALSE( game.pressed( platform::key::f1 ) );
        CHECK( game.text_events.empty() );
        CHECK( game.down( platform::mouse_button::left ) );
    }
    SUBCASE( "次のフレームは空から" )
    {
        focus.begin_frame( input );
        const fake_layer top{ .pointer = true, .keyboard = true };
        focus.add( top );
        focus.begin_frame( input );
        CHECK( focus.pointer_free() );
        CHECK( focus.keyboard_free() );
    }
}

TEST_CASE( "app::input_focus::apply: カーソルと IME は取ったレイヤーから。変換中の文字列はどれかのレイヤーが確定したら捨てる" )
{
    const std::unique_ptr<platform::window> window = make_window();
    const platform::input_state input;
    app::input_focus focus;

    // レイヤーを使わないアプリには触らない
    window->set_cursor( platform::cursor_shape::hand );
    window->set_text_input( true, { 1, 2, 3, 4 } );
    focus.begin_frame( input );
    focus.apply( *window );
    CHECK( window->cursor() == platform::cursor_shape::hand );
    CHECK( test::window_text_input( *window ).has_value() );

    // 手前のレイヤーがポインタ、奥のレイヤーがキーボード
    fake_layer top{ .pointer = true, .shape = platform::cursor_shape::text };
    fake_layer below{ .pointer = true, .keyboard = true, .shape = platform::cursor_shape::hand,
                      .caret = ui::rect{ glm::vec2( 10.5f, 20.0f ), glm::vec2( 12.0f, 40.2f ) } };
    const int cancelled = test::cancelled_compositions();
    focus.begin_frame( input );
    focus.add( top );
    focus.add( below );
    below.committed = true;   // apply() の時点の値を読む
    focus.apply( *window );
    CHECK( window->cursor() == platform::cursor_shape::text );
    const std::optional<platform::text_input_area> area = test::window_text_input( *window );
    REQUIRE( area );
    CHECK( *area == platform::text_input_area{ 10, 20, 2, 21 } );
    CHECK( test::cancelled_compositions() == cancelled + 1 );

    // レイヤーが使わなくなったら、矢印に戻し IME を止める
    top.pointer = false;
    below = {};
    focus.begin_frame( input );
    focus.add( top );
    focus.add( below );
    focus.apply( *window );
    CHECK( window->cursor() == platform::cursor_shape::arrow );
    CHECK_FALSE( test::window_text_input( *window ) );
    CHECK( test::cancelled_compositions() == cancelled + 1 );
}

TEST_CASE( "app::input_focus: wants_gamepad() を持つレイヤーはゲームパッドも取る。取られたらゲームにはつながっていることだけを渡す" )
{
    struct pad_layer : fake_layer
    {
        bool gamepad = false;
        bool wants_gamepad() const noexcept { return gamepad; }
    };
    platform::gamepad_states pads{};
    pads[ 0 ].connected = true;
    pads[ 0 ].buttons = static_cast<u16>( platform::gamepad_button::a );
    pads[ 0 ].pressed_buttons = pads[ 0 ].buttons;
    pads[ 0 ].left_stick = glm::vec2( 1.0f, 0.0f );
    const platform::input_state input;
    app::input_focus focus;

    focus.begin_frame( input, pads );
    const fake_layer plain{ .pointer = true, .keyboard = true };   // wants_gamepad() が無いレイヤーは取らない
    focus.add( plain );
    CHECK( focus.gamepad_free() );
    CHECK( focus.game_gamepads()[ 0 ].pressed( platform::gamepad_button::a ) );

    focus.begin_frame( input, pads );
    pad_layer menu;
    menu.gamepad = true;
    focus.add( menu );
    CHECK_FALSE( focus.gamepad_free() );
    const platform::gamepad_states game = focus.game_gamepads();
    CHECK( game[ 0 ].connected );
    CHECK_FALSE( game[ 0 ].down( platform::gamepad_button::a ) );
    CHECK( game[ 0 ].left_stick == glm::vec2( 0.0f ) );
}
