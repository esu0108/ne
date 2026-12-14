// 確認するダイアログ(engine/src/editor/confirm_dialog.h)

#include "editor/confirm_dialog.h"
#include "support/pointer_input.h"

#include <doctest/doctest.h>

using namespace ne;
using namespace ne::test;

namespace
{
    constexpr glm::vec2 viewport( 800.0f, 600.0f );

    platform::input_state key( platform::key k )
    {
        platform::input_state s = at( glm::vec2( -10.0f ) );
        s.keys_pressed.set( static_cast<u8>( k ) );
        s.keys_down.set( static_cast<u8>( k ) );
        s.text_events.push_back( { .type = platform::text_event::kind::key, .pressed_key = k } );
        return s;
    }

    glm::vec2 center( const ui::rect& r ) { return ( r.min + r.max ) * 0.5f; }

    struct dialog_fixture
    {
        dialog_fixture()
        {
            // 後ろの UI: 画面いっぱいの押せる箱
            ui::layout_style fill;
            fill.width = ui::length::percent( 100.0f );
            fill.height = ui::length::percent( 100.0f );
            behind_box = behind.create( behind.root(), fill );
            behind_layer = root.add_layer( behind, behind_input, { .order = 0, .default_focus = true } );
            frame();
        }
        ~dialog_fixture() { root.remove_layer( behind_layer ); }

        void frame( const platform::input_state& input = at( glm::vec2( -10.0f ) ) )
        {
            root.begin_frame( input, {}, 0.016f );
            behind_input.process( root.input( behind_layer ), {}, 0.016f );
            dialog.process();
            chosen = dialog.chosen();
            behind.update( viewport, 1.0f, 0.016f );
            dialog.end_frame( viewport, 1.0f );
            root.end_frame( viewport, 1.0f );
        }

        void open()
        {
            dialog.open( { .title = "保存しますか?", .message = "変更があります", .buttons = { "保存", "保存しない", "キャンセル" }, .accept = 0, .cancel = 2 } );
            frame();
            frame();
        }

        ui::text_system text;
        ui::ui_root root{ text };
        ui::document behind{ text };
        ui::interaction behind_input{ behind };
        ui::node behind_box;
        ui::ui_layer behind_layer = ui::no_layer;
        editor::confirm_dialog dialog{ text, root };
        std::optional<u32> chosen;
    };
}

TEST_CASE_FIXTURE( dialog_fixture, "confirm_dialog: ボタンを押すとその番号を返して閉じる。開いている間は後ろの UI に届かない" )
{
    frame( click_at( glm::vec2( 400.0f, 50.0f ) ) );
    CHECK( behind_input.clicked( behind_box ) );   // 閉じている間は届く

    open();
    REQUIRE( dialog.is_open() );
    const glm::vec2 discard = center( dialog.doc().bounds( dialog.button( 1 ) ) );
    frame( click_at( glm::vec2( 400.0f, 50.0f ) ) );   // ダイアログの外(暗い所)
    CHECK_FALSE( behind_input.clicked( behind_box ) );
    CHECK( dialog.is_open() );
    CHECK_FALSE( chosen );

    frame( click_at( discard ) );
    REQUIRE( chosen );
    CHECK( *chosen == 1 );
    CHECK_FALSE( dialog.is_open() );
}

TEST_CASE_FIXTURE( dialog_fixture, "confirm_dialog: Enter は accept、Esc は cancel。set_error で開いたまま文を足せる" )
{
    open();
    frame( key( platform::key::enter ) );
    REQUIRE( chosen );
    CHECK( *chosen == 0 );

    open();
    dialog.set_error( "書けません" );
    frame();
    CHECK( dialog.is_open() );
    frame( key( platform::key::escape ) );
    REQUIRE( chosen );
    CHECK( *chosen == 2 );
}
