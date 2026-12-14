// ui::ui_root: ポインタ・キーボードの振り分け、ポップアップのレイヤー

#include "ne/ui/ui_root.h"
#include "support/pointer_input.h"

#include <doctest/doctest.h>

#include <algorithm>

using namespace ne;
using namespace ne::ui;
using namespace ne::test;
using platform::key;

namespace
{
    constexpr glm::vec2 viewport( 1000.0f, 800.0f );

    layout_style sized( float w, float h )
    {
        layout_style l;
        l.width = length::px( w );
        l.height = length::px( h );
        l.flex_shrink = 0.0f;
        return l;
    }

    platform::input_state with_key( platform::input_state s, key k )
    {
        s.keys_pressed.set( static_cast<u8>( k ) );
        s.keys_down.set( static_cast<u8>( k ) );
        s.text_events.push_back( { .type = platform::text_event::kind::key, .pressed_key = k } );
        return s;
    }

    // ポップアップのレイヤーに (0,0)-(100,100) の四角を出すだけのポップアップ
    struct fake_popup final : ui_popup
    {
        ui_root& root;
        node box;
        bool block = false;
        int dismissed = 0;

        explicit fake_popup( ui_root& r ) : root( r ) { root.add_popup( *this ); }
        ~fake_popup() { root.remove_popup( *this ); }

        void open()
        {
            box = root.popup_document().create( root.popup_document().root(), sized( 100.0f, 100.0f ) );
            root.popup_document().update( viewport, 1.0f );
        }
        bool popup_open() const noexcept override { return box.valid(); }
        void popup_dismiss() override
        {
            root.popup_document().destroy( box );
            box = {};
            ++dismissed;
        }
        bool popup_blocks_outside() const noexcept override { return block; }
    };

    struct fixture
    {
        text_system text;
        ui_root root{ text };
        // 後ろ: (0,0)-(500,500)、手前: (0,0)-(200,200)。それより外はルートだけ(何も無い)
        document back_doc{ text };
        interaction back_ui{ back_doc };
        document front_doc{ text };
        interaction front_ui{ front_doc };
        node back_box;
        node back_field;
        node front_box;
        ui_layer back = no_layer;
        ui_layer front = no_layer;

        fixture()
        {
            visual_style v;
            v.focusable = true;
            v.cursor = platform::cursor_shape::hand;
            back_doc.edit_layout( back_doc.root() ).align_items = align::start;
            back_box = back_doc.create( back_doc.root(), sized( 500.0f, 500.0f ), v );
            visual_style field;
            field.focusable = true;
            field.text_input = true;
            back_field = back_doc.create( back_box, sized( 100.0f, 30.0f ), field );   // (0,0)-(100,30)
            front_doc.edit_layout( front_doc.root() ).align_items = align::start;
            front_box = front_doc.create( front_doc.root(), sized( 200.0f, 200.0f ), visual_style{ .focusable = true } );
            back = root.add_layer( back_doc, back_ui, { .order = 0, .default_focus = true } );
            front = root.add_layer( front_doc, front_ui, { .order = 10 } );
            frame( platform::input_state{} );
        }

        void frame( const platform::input_state& s )
        {
            root.begin_frame( s, {}, 0.016f );
            back_ui.process( root.input( back ), root.gamepads( back ), 0.016f );
            front_ui.process( root.input( front ), root.gamepads( front ), 0.016f );
            back_doc.update( viewport, 1.0f );
            front_doc.update( viewport, 1.0f );
            root.end_frame( viewport, 1.0f );
        }

        static std::size_t count( const interaction& input, event_type type )
        {
            return static_cast<std::size_t>(
                std::count_if( input.events().begin(), input.events().end(), [ & ]( const event& e ) { return e.type == type; } ) );
        }
    };
}

TEST_CASE_FIXTURE( fixture, "ui_root: ポインタは当たる一番手前の UI。ルートは何も無いとみなす。押したまま外へ出ても離すまで同じ UI" )
{
    frame( at( glm::vec2( 100.0f ) ) );
    CHECK( root.pointer_owner() == front );
    CHECK( front_ui.hovered( front_box ) );
    CHECK_FALSE( back_ui.hovered( back_box ) );
    CHECK( root.input( back ).cursor == glm::vec2( -1.0f ) );   // 持たない UI のカーソルは外

    frame( at( glm::vec2( 300.0f ) ) );
    CHECK( root.pointer_owner() == back );
    CHECK( root.cursor() == platform::cursor_shape::hand );
    frame( at( glm::vec2( 800.0f, 700.0f ) ) );
    CHECK( root.pointer_free() );
    CHECK( root.cursor() == platform::cursor_shape::arrow );

    frame( press_at( glm::vec2( 100.0f ) ) );
    CHECK( count( front_ui, event_type::press ) == 1 );
    frame( held_at( glm::vec2( 300.0f ) ) );
    CHECK( root.pointer_owner() == front );   // 押したまま
    frame( release_at( glm::vec2( 300.0f ) ) );
    CHECK( root.pointer_owner() == front );
    CHECK( count( front_ui, event_type::release ) == 1 );
    CHECK( count( back_ui, event_type::release ) == 0 );
    frame( at( glm::vec2( 300.0f ) ) );
    CHECK( root.pointer_owner() == back );

    // 独自の当たり判定
    document side_doc{ text };
    interaction side_ui{ side_doc };
    const ui_layer side = root.add_layer( side_doc, side_ui, { .order = 20, .hit = []( glm::vec2 p ) { return p.x > 900.0f; } } );
    frame( at( glm::vec2( 950.0f, 10.0f ) ) );
    CHECK( root.pointer_owner() == side );
    frame( at( glm::vec2( 100.0f ) ) );
    CHECK( root.pointer_owner() == front );
    root.remove_layer( side );
    frame( at( glm::vec2( 950.0f, 10.0f ) ) );
    CHECK( root.pointer_free() );
}

TEST_CASE_FIXTURE( fixture, "ui_root: キーボードは最後に押した UI(初めと何も無い所は default_focus)。ほかの UI にはキーの状態も渡さない" )
{
    CHECK( root.keyboard_owner() == back );
    frame( with_key( at( glm::vec2( 999.0f ) ), key::a ) );
    CHECK( root.input( back ).pressed( key::a ) );
    CHECK_FALSE( root.input( front ).down( key::a ) );
    CHECK( root.input( front ).text_events.empty() );

    frame( click_at( glm::vec2( 100.0f ) ) );
    CHECK( root.keyboard_owner() == front );
    CHECK( root.has_keyboard( front ) );
    frame( with_key( at( glm::vec2( 999.0f ) ), key::a ) );
    CHECK( root.input( front ).pressed( key::a ) );
    CHECK_FALSE( root.input( back ).down( key::a ) );

    frame( click_at( glm::vec2( 900.0f, 700.0f ) ) );   // 何も無い所
    CHECK( root.keyboard_owner() == back );

    // 押してもフォーカスを取らない UI
    document bar_doc{ text };
    interaction bar_ui{ bar_doc };
    const ui_layer bar = root.add_layer( bar_doc, bar_ui, { .order = 30, .hit = []( glm::vec2 p ) { return p.y > 780.0f; }, .takes_focus = false } );
    frame( click_at( glm::vec2( 500.0f, 790.0f ) ) );
    CHECK( root.pointer_owner() == bar );
    CHECK( root.keyboard_owner() == back );

    // キーボードを取る: ほかの UI を押すと外れる
    root.capture_keyboard( bar );
    frame( at( glm::vec2( 999.0f ) ) );
    CHECK( root.keyboard_owner() == bar );
    CHECK( root.keyboard_captured( bar ) );
    CHECK_FALSE( root.keyboard_free() );
    frame( click_at( glm::vec2( 100.0f ) ) );
    CHECK_FALSE( root.keyboard_captured( bar ) );
    CHECK( root.keyboard_owner() == front );
    root.remove_layer( bar );
}

TEST_CASE_FIXTURE( fixture, "ui_root: keyboard_free は文字の入力フィールドにフォーカスがあると false。IME の位置はキーボードの所有者のもの" )
{
    CHECK( root.keyboard_free() );
    frame( click_at( glm::vec2( 50.0f, 15.0f ) ) );   // 手前の UI の上
    CHECK( root.keyboard_free() );
    frame( click_at( glm::vec2( 300.0f ) ) );
    back_ui.set_focus( back_field );
    frame( at( glm::vec2( 300.0f ) ) );
    CHECK( root.keyboard_owner() == back );
    CHECK_FALSE( root.keyboard_free() );

    root.report_text_input( front, rect{ glm::vec2( 1.0f ), glm::vec2( 2.0f, 20.0f ) } );
    CHECK_FALSE( root.text_input() );
    root.report_text_input( back, rect{ glm::vec2( 10.0f ), glm::vec2( 11.0f, 30.0f ) } );
    REQUIRE( root.text_input() );
    CHECK( root.text_input()->min == glm::vec2( 10.0f ) );
    frame( at( glm::vec2( 300.0f ) ) );
    CHECK_FALSE( root.text_input() );   // フレームごと

    // ほかの UI・何も無い所を押すとフォーカスが外れる(入力フィールドの編集を終える)
    frame( click_at( glm::vec2( 100.0f ) ) );
    CHECK_FALSE( back_ui.focus().valid() );
    CHECK( count( back_ui, event_type::blur ) == 1 );
    CHECK( front_ui.focus() == front_box );
    frame( click_at( glm::vec2( 900.0f, 700.0f ) ) );
    CHECK_FALSE( front_ui.focus().valid() );
    CHECK( root.keyboard_free() );
}

TEST_CASE_FIXTURE( fixture, "ui_root: ポップアップが開いている間はポインタ・キーをポップアップのレイヤーへ。外を押すと閉じて下の UI に届く" )
{
    fake_popup popup( root );
    popup.open();
    frame( at( glm::vec2( 300.0f ) ) );
    CHECK( root.popup_open() );
    CHECK( root.pointer_owner() == root.popup_layer() );
    CHECK( root.keyboard_owner() == root.popup_layer() );
    CHECK_FALSE( back_ui.hovered( back_box ) );
    CHECK_FALSE( root.keyboard_free() );

    frame( at( glm::vec2( 50.0f ) ) );   // ポップアップの上
    CHECK( root.pointer_owner() == root.popup_layer() );
    frame( press_at( glm::vec2( 50.0f ) ) );
    CHECK( popup.dismissed == 0 );
    CHECK( count( front_ui, event_type::press ) == 0 );
    frame( release_at( glm::vec2( 50.0f ) ) );

    frame( press_at( glm::vec2( 300.0f ) ) );   // 外: 閉じて、後ろの UI が押される
    CHECK( popup.dismissed == 1 );
    CHECK_FALSE( root.popup_open() );
    CHECK( root.pointer_owner() == back );
    CHECK( count( back_ui, event_type::press ) == 1 );
    CHECK( root.keyboard_owner() == back );
    frame( release_at( glm::vec2( 300.0f ) ) );
    CHECK( count( back_ui, event_type::click ) == 1 );

    // 外を押した操作を届けないポップアップ: 押したのも離したのも届かない
    popup.block = true;
    popup.open();
    frame( click_at( glm::vec2( 100.0f ) ) );   // 手前の UI を押してキーボードの所有者にする…のは届かない
    CHECK( popup.dismissed == 2 );
    CHECK( count( front_ui, event_type::press ) == 0 );
    CHECK( count( front_ui, event_type::click ) == 0 );
    CHECK( root.keyboard_owner() == back );
    popup.open();
    frame( press_at( glm::vec2( 300.0f ) ) );
    CHECK( popup.dismissed == 3 );
    CHECK( count( back_ui, event_type::press ) == 0 );
    frame( release_at( glm::vec2( 300.0f ) ) );
    CHECK( count( back_ui, event_type::release ) == 0 );
    frame( click_at( glm::vec2( 300.0f ) ) );   // 次からは普通に届く
    CHECK( count( back_ui, event_type::click ) == 1 );

    // close_popups
    popup.open();
    root.close_popups();
    CHECK( popup.dismissed == 4 );
    CHECK_FALSE( root.popup_open() );
}

TEST_CASE_FIXTURE( fixture, "ui_root: 処理済みにしたキーは key_handled。次のフレームで消える" )
{
    platform::input_state s = with_key( with_key( at( glm::vec2( 999.0f ) ), key::a ), key::escape );
    frame( s );
    REQUIRE( root.raw_input().text_events.size() == 2 );
    CHECK_FALSE( root.key_handled( 1 ) );
    root.handle_key( 1 );
    root.handle_key( 9 );   // 範囲の外は何もしない
    CHECK( root.key_handled( 1 ) );
    CHECK_FALSE( root.key_handled( 0 ) );
    CHECK( root.input( back ).text_events[ 1 ].pressed_key == key::escape );   // キーボードの所有者の入力でも同じ番号
    frame( at( glm::vec2( 999.0f ) ) );
    CHECK_FALSE( root.key_handled( 1 ) );
}
