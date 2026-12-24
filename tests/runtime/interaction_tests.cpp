// ui::interaction: ポインタ(乗る・押す・クリック・ドラッグ・ホイール)、フォーカス(Tab・方向・決定・戻る)、ゲームパッド。

#include "ne/ui/interaction.h"
#include "support/pointer_input.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

using namespace ne;
using namespace ne::ui;
using namespace ne::test;
using platform::gamepad_button;
using platform::key;
using platform::mouse_button;

namespace
{
    layout_style sized( float w, float h )
    {
        layout_style l;
        l.width = length::px( w );
        l.height = length::px( h );
        return l;
    }

    visual_style focusable_visual()
    {
        visual_style v;
        v.focusable = true;
        return v;
    }

    struct fixture
    {
        text_system text;
        document doc{ text };
        interaction ui{ doc, { .smooth_scroll_time = 0.0f } };   // 滑らかなスクロールは専用のテストで確認する

        fixture() { doc.edit_layout( doc.root() ).align_items = align::start; }

        void update( float scale = 1.0f ) { doc.update( glm::vec2( 1000.0f, 1000.0f ), scale ); }

        static platform::input_state keys( std::initializer_list<key> pressed, std::initializer_list<key> held = {} )
        {
            platform::input_state s;
            for( const key k : pressed )
            {
                s.keys_pressed.set( static_cast<u8>( k ) );
                s.keys_down.set( static_cast<u8>( k ) );
            }
            for( const key k : held )
            {
                s.keys_down.set( static_cast<u8>( k ) );
            }
            return s;
        }

        void process( const platform::input_state& s, float dt = 0.016f ) { ui.process( s, {}, dt ); }

        void process_pad( const platform::gamepad_state& pad, float dt = 0.016f )
        {
            platform::gamepad_states pads{};
            pads[ 2 ] = pad;
            ui.process( {}, pads, dt );
        }

        std::size_t count( event_type type, node target = {} ) const
        {
            return static_cast<std::size_t>( std::count_if( ui.events().begin(), ui.events().end(), [ & ]( const event& e )
                                                            { return e.type == type && ( !target.valid() || e.target == target ); } ) );
        }
    };

    platform::gamepad_state pad( u16 down, u16 pressed = 0 )
    {
        platform::gamepad_state s;
        s.connected = true;
        s.buttons = down;
        s.pressed_buttons = pressed;
        return s;
    }
}

TEST_CASE_FIXTURE( fixture, "乗った・離れた: 差分の要素にだけ enter / leave が届き、hovered は先祖にも立つ" )
{
    const node panel = doc.create( doc.root(), sized( 200, 200 ) );
    layout_style l = sized( 50, 50 );
    const node a = doc.create( panel, l );
    const node b = doc.create( panel, l );
    update();

    process( at( { 10, 10 } ) );
    CHECK( ui.hover_target() == a );
    CHECK( count( event_type::pointer_enter, panel ) == 1 );
    CHECK( count( event_type::pointer_enter, a ) == 1 );
    CHECK( ui.hovered( panel ) );
    CHECK_FALSE( ui.hovered( b ) );

    process( at( { 60, 10 } ) );   // a → b(panel はそのまま)
    CHECK( ui.hover_target() == b );
    CHECK( count( event_type::pointer_leave, a ) == 1 );
    CHECK( count( event_type::pointer_enter, b ) == 1 );
    CHECK( count( event_type::pointer_enter, panel ) == 0 );

    platform::input_state outside;
    process( outside );   // ウィンドウの外
    CHECK_FALSE( ui.hover_target().valid() );
    CHECK( count( event_type::pointer_leave ) == 3 );   // b・panel・ルート
}

TEST_CASE_FIXTURE( fixture, "クリック: 押した要素の中で離すと届き、先祖でも受け取れる。外で離すと届かない" )
{
    const node panel = doc.create( doc.root(), sized( 200, 200 ) );
    const node button = doc.create( panel, sized( 50, 50 ) );
    update();

    process( click_at( { 10, 10 } ) );   // 1 フレームで押して離した
    CHECK( ui.clicked( button ) );
    CHECK( ui.clicked( panel ) );
    CHECK( count( event_type::press ) == 1 );
    CHECK( count( event_type::release ) == 1 );

    platform::input_state down = at( { 10, 10 } );
    down.pointer_events.push_back( { mouse_button::left, true, { 10, 10 } } );
    down.buttons_down.set( 0 );
    process( down );
    CHECK( ui.pressed( button ) );
    CHECK( ui.press_target() == button );

    platform::input_state up = at( { 100, 100 } );   // ボタンの外(panel の中)で離す
    up.pointer_events.push_back( { mouse_button::left, false, { 100, 100 } } );
    process( up );
    CHECK_FALSE( ui.clicked( button ) );
    CHECK_FALSE( ui.pressed( button ) );
}

TEST_CASE_FIXTURE( fixture, "キャプチャとドラッグ: 遊びを超えたら始まり、外へ出ても押した要素が受け取る。離すとクリックにはならない" )
{
    visual_style drag;
    drag.draggable = true;
    const node handle = doc.create( doc.root(), sized( 50, 50 ), drag );
    update( 2.0f );   // 遊び 4 論理 = 8 物理ピクセル

    platform::input_state s = at( { 10, 10 } );
    s.pointer_events.push_back( { mouse_button::left, true, { 10, 10 } } );
    s.buttons_down.set( 0 );
    process( s );

    s = at( { 16, 10 } );   // 6 物理ピクセル: まだ
    s.buttons_down.set( 0 );
    process( s );
    CHECK_FALSE( ui.dragging( handle ) );

    s = at( { 300, 10 } );   // 要素の外
    s.buttons_down.set( 0 );
    process( s );
    CHECK( ui.dragging( handle ) );
    CHECK( count( event_type::drag_start, handle ) == 1 );
    CHECK( ui.drag_delta() == glm::vec2( 290, 0 ) );   // 押した位置から

    s = at( { 310, 20 } );
    s.buttons_down.set( 0 );
    process( s );
    CHECK( ui.drag_delta() == glm::vec2( 10, 10 ) );
    CHECK( count( event_type::drag, handle ) == 1 );

    s = at( { 20, 20 } );   // 要素の中へ戻って離す
    s.pointer_events.push_back( { mouse_button::left, false, { 20, 20 } } );
    process( s );
    CHECK( count( event_type::drag_end, handle ) == 1 );
    CHECK_FALSE( ui.clicked( handle ) );
    CHECK_FALSE( ui.dragging( handle ) );
}

TEST_CASE_FIXTURE( fixture, "ドラッグできない要素は、押したあと動いても中で離せばクリック。子(画像など)を押しても先祖で受け取れる" )
{
    const node button = doc.create( doc.root(), sized( 100, 100 ) );
    const node picture = doc.create( button, sized( 40, 40 ) );
    update();

    platform::input_state s = at( { 10, 10 } );
    s.pointer_events.push_back( { mouse_button::left, true, { 10, 10 } } );   // 子を押す
    s.buttons_down.set( 0 );
    process( s );
    CHECK( ui.press_target() == picture );
    CHECK( ui.pressed( button ) );

    s = at( { 60, 70 } );   // 遊びより大きく動いた
    s.buttons_down.set( 0 );
    process( s );
    CHECK_FALSE( ui.dragging( button ) );
    CHECK( count( event_type::drag_start ) == 0 );

    s = at( { 60, 70 } );
    s.pointer_events.push_back( { mouse_button::left, false, { 60, 70 } } );
    process( s );
    CHECK( ui.clicked( button ) );
    CHECK_FALSE( ui.clicked( picture ) );   // 離したのは画像の外(共通の先祖の button に届く)
    CHECK( count( event_type::click, button ) == 1 );
    CHECK( count( event_type::drag_end ) == 0 );
}

TEST_CASE_FIXTURE( fixture, "押した位置からほとんど動かずに離せば、要素の外(隙間)でもクリックになる" )
{
    layout_style row;
    row.gap = glm::vec2( 8.0f, 0.0f );
    const node list = doc.create( doc.root(), row );
    const node a = doc.create( list, sized( 50, 50 ) );
    const node b = doc.create( list, sized( 50, 50 ) );
    update( 2.0f );   // a は 0〜100、隙間 100〜116、b は 116〜(物理ピクセル)

    platform::input_state s = at( { 97, 20 } );
    s.pointer_events = { { mouse_button::left, true, { 97, 20 } }, { mouse_button::left, false, { 104, 20 } } };   // 7 物理 = 3.5 論理
    process( s );
    CHECK( ui.clicked( a ) );

    s.pointer_events = { { mouse_button::left, true, { 97, 20 } }, { mouse_button::left, false, { 120, 20 } } };   // b まで動いた
    process( s );
    CHECK_FALSE( ui.clicked( a ) );
    CHECK_FALSE( ui.clicked( b ) );
    CHECK( ui.clicked( list ) );   // 共通の先祖
}

TEST_CASE_FIXTURE( fixture, "続けて別の要素をクリックしても、それぞれ届く" )
{
    const node a = doc.create( doc.root(), sized( 50, 50 ) );
    const node b = doc.create( doc.root(), sized( 50, 50 ) );
    update();

    process( click_at( { 10, 10 } ) );
    CHECK( ui.clicked( a ) );
    process( click_at( { 10, 60 } ) );
    CHECK( ui.clicked( b ) );
    CHECK_FALSE( ui.clicked( a ) );

    // 1 フレームの間に2つともクリックした
    platform::input_state s = at( { 10, 60 } );
    s.pointer_events = { { mouse_button::left, true, { 10, 10 } }, { mouse_button::left, false, { 12, 12 } },
                         { mouse_button::left, true, { 10, 60 } }, { mouse_button::left, false, { 10, 60 } } };
    process( s );
    CHECK( count( event_type::click, a ) == 1 );
    CHECK( count( event_type::click, b ) == 1 );
}

TEST_CASE_FIXTURE( fixture, "ダブルクリック: 同じ要素を間隔と位置の差の中で2回押すと届く(押した後)。3回目は新しい1回目" )
{
    const node panel = doc.create( doc.root(), sized( 200, 200 ) );
    const node a = doc.create( panel, sized( 50, 50 ) );
    const node b = doc.create( panel, sized( 50, 50 ) );
    update();
    const auto clicks = []( glm::vec2 p ) {
        platform::input_state s = click_at( p );
        s.double_click_time = 0.5f;
        s.double_click_distance = 2.0f;
        return s;
    };

    process( clicks( { 10, 10 } ) );
    CHECK_FALSE( ui.double_clicked( a ) );
    process( clicks( { 11, 12 } ), 0.2f );   // 縦横それぞれ 2 以内
    CHECK( ui.double_clicked( a ) );
    CHECK( ui.double_clicked( panel ) );   // 先祖でも受け取れる
    CHECK( ui.events()[ 1 ].type == event_type::double_click );   // press の後
    CHECK( ui.clicked( a ) );   // クリックも届く
    process( clicks( { 10, 10 } ), 0.1f );   // 3 回目
    CHECK_FALSE( ui.double_clicked( a ) );
    process( clicks( { 10, 10 } ), 0.1f );
    CHECK( ui.double_clicked( a ) );

    process( clicks( { 10, 10 } ), 1.0f );
    process( clicks( { 10, 10 } ), 0.6f );   // 間が空きすぎ
    CHECK_FALSE( ui.double_clicked( a ) );
    process( clicks( { 14, 10 } ), 0.1f );   // 離れすぎ
    CHECK_FALSE( ui.double_clicked( a ) );
    process( clicks( { 60, 10 } ), 0.1f );   // 別の要素
    CHECK_FALSE( ui.double_clicked( b ) );
    process( clicks( { 60, 10 } ), 0.1f );
    CHECK( ui.double_clicked( b ) );
    CHECK_FALSE( ui.double_clicked( a ) );
}

TEST_CASE_FIXTURE( fixture, "ホイール: 一番近いずらせるスクロールの要素をずらし、端なら外側へ回す" )
{
    layout_style outer_layout = sized( 200, 200 );
    outer_layout.overflow = overflow::scroll;
    outer_layout.direction = flex_direction::column;
    const node outer = doc.create( doc.root(), outer_layout );
    layout_style inner_layout = sized( 200, 100 );
    inner_layout.overflow = overflow::scroll;
    inner_layout.direction = flex_direction::column;
    inner_layout.flex_shrink = 0.0f;
    const node inner = doc.create( outer, inner_layout );
    layout_style tall = sized( 200, 150 );
    tall.flex_shrink = 0.0f;
    doc.create( inner, tall );   // inner は 50 ずらせる
    doc.create( outer, tall );   // outer は 100 + 150 - 200 = 50 ずらせる
    update();
    REQUIRE( doc.scroll_range( inner ).y == doctest::Approx( 50.0f ) );
    REQUIRE( doc.scroll_range( outer ).y == doctest::Approx( 50.0f ) );

    platform::input_state s = at( { 10, 10 } );
    s.wheel = -0.5f;   // 手前へ半ノッチ = 24 ずらす
    process( s );
    CHECK( doc.scroll( inner ).y == doctest::Approx( 24.0f ) );
    CHECK( doc.scroll( outer ).y == 0.0f );

    s.wheel = -2.0f;
    process( s );
    CHECK( doc.scroll( inner ).y == doctest::Approx( 50.0f ) );   // 端で止まる

    process( s );   // inner は端なので outer がずれる
    CHECK( doc.scroll( outer ).y == doctest::Approx( 50.0f ) );
}

TEST_CASE_FIXTURE( fixture, "滑らかなスクロール: 行き先へ近づき、続けて回すと行き先から足す。ゲームが動かしたら止める" )
{
    layout_style view = sized( 100, 100 );
    view.overflow = overflow::scroll;
    view.direction = flex_direction::column;
    const node list = doc.create( doc.root(), view );
    layout_style tall = sized( 100, 1000 );
    tall.flex_shrink = 0.0f;
    doc.create( list, tall );
    update();

    interaction smooth( doc, { .wheel_step = 50.0f, .smooth_scroll_time = 0.1f } );
    platform::input_state s = at( { 10, 10 } );
    s.wheel = -1.0f;
    smooth.process( s, {}, 0.1f );   // 時定数の分: 1 - e^-1 ≒ 63%
    CHECK( doc.scroll( list ).y == doctest::Approx( 50.0f * ( 1.0f - std::exp( -1.0f ) ) ).epsilon( 0.01 ) );
    CHECK( smooth.animating() );

    smooth.process( s, {}, 0.0f );   // 途中でもう1ノッチ: 行き先は 100
    for( int i = 0; i < 60; ++i )
    {
        smooth.process( at( { 10, 10 } ), {}, 0.016f );
    }
    CHECK( doc.scroll( list ).y == doctest::Approx( 100.0f ) );
    CHECK_FALSE( smooth.animating() );

    s.wheel = -1.0f;
    smooth.process( s, {}, 0.016f );
    REQUIRE( smooth.animating() );
    doc.set_scroll( list, glm::vec2( 0.0f, 500.0f ) );   // ゲームが動かした
    smooth.process( at( { 10, 10 } ), {}, 0.016f );
    CHECK_FALSE( smooth.animating() );
    CHECK( doc.scroll( list ).y == doctest::Approx( 500.0f ) );

    s.wheel = 100.0f;   // 端を越えて回しても行き先は 0 に収める
    for( int i = 0; i < 80; ++i )
    {
        smooth.process( i == 0 ? s : at( { 10, 10 } ), {}, 0.016f );
    }
    CHECK( doc.scroll( list ).y == 0.0f );
}

TEST_CASE_FIXTURE( fixture, "Tab: 要素の順にフォーカスが回り、Shift+Tab で戻る。押すとフォーカスできる先祖に移る" )
{
    const node a = doc.create( doc.root(), sized( 50, 50 ), focusable_visual() );
    const node group = doc.create( doc.root(), sized( 100, 50 ) );
    const node b = doc.create( group, sized( 50, 50 ), focusable_visual() );
    const node hidden = doc.create( group, sized( 50, 50 ), focusable_visual() );
    doc.edit_layout( hidden ).display = display::none;
    const node c = doc.create( doc.root(), sized( 50, 50 ), focusable_visual() );
    const node label = doc.create( c, sized( 20, 20 ) );
    update();

    process( keys( { key::tab } ) );
    CHECK( ui.focused( a ) );
    CHECK( ui.focus_visible() );
    process( keys( { key::tab } ) );
    CHECK( ui.focused( b ) );
    CHECK( ui.focus_within( group ) );
    CHECK( count( event_type::blur, a ) == 1 );
    CHECK( count( event_type::focus, b ) == 1 );
    process( keys( { key::tab } ) );
    CHECK( ui.focused( c ) );   // display::none は飛ばす
    process( keys( { key::tab } ) );
    CHECK( ui.focused( a ) );   // 最後から最初へ
    process( keys( { key::tab }, { key::shift } ) );
    CHECK( ui.focused( c ) );

    process( click_at( doc.bounds( b ).min + glm::vec2( 1.0f ) ) );
    CHECK( ui.focused( b ) );
    CHECK_FALSE( ui.focus_visible() );   // ポインタで移したら枠は見せない

    process( click_at( doc.bounds( label ).min + glm::vec2( 1.0f ) ) );
    CHECK( ui.focused( c ) );   // 子を押してもフォーカスは先祖のボタンへ

    process( click_at( { 900, 900 } ) );   // 何も無い所
    CHECK_FALSE( ui.focus().valid() );
}

TEST_CASE_FIXTURE( fixture, "方向: 指した向きで一番近い要素へ移り、押し続けると間を置いて繰り返す" )
{
    // 3x3 の格子
    layout_style grid = sized( 300, 300 );
    grid.wrap = flex_wrap::wrap;
    const node container = doc.create( doc.root(), grid );
    std::vector<node> cells;
    for( int i = 0; i < 9; ++i )
    {
        layout_style cell = sized( 80, 80 );
        cell.margin = edges::all( 10 );
        cells.push_back( doc.create( container, cell, focusable_visual() ) );
    }
    update();

    process( keys( { key::right }, { key::right } ) );   // フォーカスが無ければ最初の要素
    CHECK( ui.focused( cells[ 0 ] ) );
    process( keys( {} ), 0.016f );                       // 離した
    process( keys( { key::right }, { key::right } ) );
    CHECK( ui.focused( cells[ 1 ] ) );

    process( keys( {}, { key::right } ), 0.3f );   // まだ繰り返さない
    CHECK( ui.focused( cells[ 1 ] ) );
    process( keys( {}, { key::right } ), 0.1f );   // 0.35 を超えた
    CHECK( ui.focused( cells[ 2 ] ) );
    process( keys( {}, { key::right } ), 0.25f );  // 右の端: 動かない
    CHECK( ui.focused( cells[ 2 ] ) );

    process( keys( {} ) );
    process( keys( { key::down }, { key::down } ) );
    CHECK( ui.focused( cells[ 5 ] ) );   // 真下(斜めの 4 より近い)
    process( keys( {} ) );
    process( keys( { key::left }, { key::left } ) );
    CHECK( ui.focused( cells[ 4 ] ) );
    process( keys( {} ) );
    process( keys( { key::up }, { key::up } ) );
    CHECK( ui.focused( cells[ 1 ] ) );
}

TEST_CASE_FIXTURE( fixture, "決定と戻る: Enter はフォーカスの要素へのクリック、押している間は pressed。Esc で cancelled" )
{
    const node a = doc.create( doc.root(), sized( 50, 50 ), focusable_visual() );
    update();

    process( keys( { key::enter } ) );   // フォーカスが無ければ何もしない
    CHECK_FALSE( ui.clicked( a ) );

    ui.set_focus( a, input_source::keyboard );
    process( keys( { key::enter } ) );
    CHECK( ui.clicked( a ) );
    CHECK( ui.pressed( a ) );
    process( keys( {}, { key::enter } ) );
    CHECK_FALSE( ui.clicked( a ) );   // 押し続けてもクリックは1回
    CHECK( ui.pressed( a ) );
    process( keys( {} ) );
    CHECK_FALSE( ui.pressed( a ) );

    process( keys( { key::escape } ) );
    CHECK( ui.cancelled() );
    CHECK( count( event_type::cancel, a ) == 1 );
    process( keys( {} ) );
    CHECK_FALSE( ui.cancelled() );
}

TEST_CASE_FIXTURE( fixture, "ゲームパッド: 十字キー・左スティックで移り、A で決定、B で戻る。無効にすれば何もしない" )
{
    const node a = doc.create( doc.root(), sized( 50, 50 ), focusable_visual() );
    const node b = doc.create( doc.root(), sized( 50, 50 ), focusable_visual() );
    update();

    const u16 right = static_cast<u16>( gamepad_button::dpad_right );
    process_pad( pad( right, right ) );
    CHECK( ui.focused( a ) );
    CHECK( ui.focus_visible() );
    CHECK( ui.events().back().source == input_source::gamepad );
    process_pad( pad( 0 ) );

    platform::gamepad_state stick = pad( 0 );
    stick.left_stick = { 0.1f, -0.8f };   // 下(ルートは縦並び)
    process_pad( stick );
    CHECK( ui.focused( b ) );
    stick.left_stick = { 0.3f, 0.0f };   // しきい値の内側 = 離した
    process_pad( stick );

    const u16 button_a = static_cast<u16>( gamepad_button::a );
    process_pad( pad( button_a, button_a ) );
    CHECK( ui.clicked( b ) );
    CHECK( ui.pressed( b ) );

    const u16 button_b = static_cast<u16>( gamepad_button::b );
    process_pad( pad( button_b, button_b ) );
    CHECK( ui.cancelled() );
    CHECK_FALSE( ui.pressed( b ) );

    platform::gamepad_state disconnected = pad( button_a, button_a );
    disconnected.connected = false;
    process_pad( disconnected );
    CHECK_FALSE( ui.clicked( b ) );

    interaction quiet( doc, { .gamepad_navigation = false } );
    platform::gamepad_states pads{};
    pads[ 0 ] = pad( right, right );
    quiet.process( {}, pads, 0.016f );
    CHECK_FALSE( quiet.focus().valid() );
}

TEST_CASE_FIXTURE( fixture, "スクロールの中の要素へフォーカスを移すと、見える位置までずらす" )
{
    layout_style list_layout = sized( 100, 100 );
    list_layout.overflow = overflow::scroll;
    list_layout.direction = flex_direction::column;
    const node list = doc.create( doc.root(), list_layout );
    std::vector<node> items;
    for( int i = 0; i < 5; ++i )
    {
        layout_style item = sized( 100, 40 );
        item.flex_shrink = 0.0f;
        items.push_back( doc.create( list, item, focusable_visual() ) );
    }
    update( 2.0f );

    ui.set_focus( items[ 3 ], input_source::keyboard );   // 120〜160(論理): 下へ 60 ずらす
    CHECK( doc.scroll( list ).y == doctest::Approx( 60.0f ) );
    update( 2.0f );

    ui.set_focus( items[ 0 ], input_source::keyboard );
    CHECK( doc.scroll( list ).y == doctest::Approx( 0.0f ) );
    update( 2.0f );

    ui.set_focus( items[ 4 ], input_source::pointer );   // ポインタで移したときはずらさない
    CHECK( doc.scroll( list ).y == doctest::Approx( 0.0f ) );
}

TEST_CASE_FIXTURE( fixture, "カーソルの形は乗っている要素か先祖のもの。押している間は押した要素のまま。消えた要素は手放す" )
{
    visual_style hand;
    hand.cursor = platform::cursor_shape::hand;
    const node button = doc.create( doc.root(), sized( 50, 50 ), hand );
    const node icon = doc.create( button, sized( 10, 10 ) );
    const node other = doc.create( doc.root(), sized( 50, 50 ) );
    update();
    (void)other;

    process( at( { 2, 2 } ) );
    CHECK( ui.hover_target() == icon );
    CHECK( ui.cursor() == platform::cursor_shape::hand );

    platform::input_state s = at( { 5, 5 } );
    s.pointer_events.push_back( { mouse_button::left, true, { 5, 5 } } );
    s.buttons_down.set( 0 );
    process( s );
    s = at( { 70, 5 } );
    s.buttons_down.set( 0 );
    process( s );
    CHECK( ui.cursor() == platform::cursor_shape::hand );

    doc.destroy( button );
    update();
    process( s );
    CHECK_FALSE( ui.press_target().valid() );
    CHECK( ui.cursor() == platform::cursor_shape::arrow );
}

namespace
{
    // 縦にずらせる 100x100 の箱(中身 400。既定のスクロールバー: 隙間 3、当たり判定の太さ 10)
    struct scroll_fixture : fixture
    {
        node view;
        node content;

        scroll_fixture()
        {
            layout_style l = sized( 100, 100 );
            l.overflow = overflow::scroll;
            l.direction = flex_direction::column;
            view = doc.create( doc.root(), l );
            layout_style tall = sized( 100, 400 );
            tall.flex_shrink = 0.0f;
            content = doc.create( view, tall );
            update();
        }
    };
}

TEST_CASE_FIXTURE( scroll_fixture, "スクロールバー: ずらせる向きにだけ出る。つまみの長さは見えている割合、位置はずらした量" )
{
    CHECK_FALSE( doc.scrollbar( view, 0 ) );
    const auto bar = doc.scrollbar( view, 1 );
    REQUIRE( bar );
    CHECK( bar->track.min.x == doctest::Approx( 87.0f ) );   // 100 - 3 - 10
    CHECK( bar->track.max.x == doctest::Approx( 97.0f ) );
    CHECK( bar->track.height() == doctest::Approx( 94.0f ) );
    CHECK( bar->thumb.height() == doctest::Approx( 24.0f ) );   // 94 × 100 / 400 = 23.5 は最小の長さ 24 に広げる
    CHECK( bar->thumb.min.y == doctest::Approx( 3.0f ) );

    doc.set_scroll( view, glm::vec2( 0.0f, 300.0f ) );   // 一番下
    CHECK( doc.scrollbar( view, 1 )->thumb.max.y == doctest::Approx( 97.0f ) );

    doc.edit_visual( view ).scrollbar.visible = false;
    update();   // 形式の変更は update() で反映する
    CHECK_FALSE( doc.scrollbar( view, 1 ) );
}

TEST_CASE_FIXTURE( scroll_fixture, "つまみをドラッグするとずれ、下の要素には押した・クリックが届かない。乗ると太く描く" )
{
    const glm::vec2 on_thumb( 92.0f, 10.0f );
    process( at( on_thumb ) );
    CHECK( doc.scrollbar_state_of( view, 1 ) == scrollbar_state::hovered );
    CHECK( ui.hover_target() == view );
    CHECK( ui.cursor() == platform::cursor_shape::arrow );

    platform::input_state s = at( on_thumb );
    s.pointer_events.push_back( { mouse_button::left, true, on_thumb } );
    s.buttons_down.set( 0 );
    process( s );
    CHECK( count( event_type::press ) == 0 );
    CHECK( doc.scrollbar_state_of( view, 1 ) == scrollbar_state::dragging );

    // つまみの動ける幅は 94 - 24 = 70。半分動かすと、ずらせる量 300 の半分
    s = at( on_thumb + glm::vec2( 30.0f, 35.0f ) );   // 横にずれても続く
    s.buttons_down.set( 0 );
    process( s );
    CHECK( doc.scroll( view ).y == doctest::Approx( 150.0f ) );

    s = at( on_thumb + glm::vec2( 0.0f, 500.0f ) );
    s.buttons_down.set( 0 );
    process( s );
    CHECK( doc.scroll( view ).y == doctest::Approx( 300.0f ) );   // 端で止まる

    s = at( { 50, 50 } );
    s.pointer_events.push_back( { mouse_button::left, false, { 50, 50 } } );
    process( s );
    CHECK( count( event_type::click ) == 0 );
    CHECK( count( event_type::release ) == 0 );
    CHECK( doc.scrollbar_state_of( view, 1 ) == scrollbar_state::normal );
    CHECK( ui.hover_target() == content );
}

TEST_CASE_FIXTURE( scroll_fixture, "capturing: 要素かつまみを押している間は true。離すと false" )
{
    CHECK_FALSE( ui.capturing() );
    process( press_at( { 50.0f, 50.0f } ) );   // 中身を押す
    CHECK( ui.capturing() );
    process( held_at( { 500.0f, 500.0f } ) );   // 外へ出ても押している間は続く
    CHECK( ui.capturing() );
    process( release_at( { 500.0f, 500.0f } ) );
    CHECK_FALSE( ui.capturing() );

    process( press_at( { 92.0f, 10.0f } ) );   // つまみ(下の要素は押していない)
    CHECK( ui.press_target() == node{} );
    CHECK( ui.capturing() );
    process( held_at( { 600.0f, 80.0f } ) );   // ほかのパネルがある辺りへ行ってもつかんだまま
    CHECK( ui.capturing() );
    CHECK( doc.scrollbar_state_of( view, 1 ) == scrollbar_state::dragging );
    process( release_at( { 600.0f, 80.0f } ) );
    CHECK_FALSE( ui.capturing() );
}

TEST_CASE_FIXTURE( scroll_fixture, "溝を押すと、つまみの方へ1画面分(90%)ずれる" )
{
    process( click_at( { 92.0f, 80.0f } ) );   // つまみより下
    CHECK( doc.scroll( view ).y == doctest::Approx( 90.0f ) );
    update();
    process( click_at( { 92.0f, 5.0f } ) );    // つまみより上
    CHECK( doc.scroll( view ).y == doctest::Approx( 0.0f ) );
    CHECK( count( event_type::click ) == 0 );
}

TEST_CASE_FIXTURE( scroll_fixture, "溝を押し続けると、間を置いて1画面分ずつ繰り返し、つまみがカーソルに届いたら止まる" )
{
    // 溝 3..97(動ける幅 70)、つまみ 24。ずらせる量 300、1画面 90
    process( press_at( { 92.0f, 85.0f } ) );
    CHECK( doc.scroll( view ).y == doctest::Approx( 90.0f ) );
    CHECK( ui.capturing() );
    update();
    process( held_at( { 92.0f, 85.0f } ), 0.3f );   // まだ間を置いている(0.35)
    CHECK( doc.scroll( view ).y == doctest::Approx( 90.0f ) );
    update();
    process( held_at( { 92.0f, 85.0f } ), 0.1f );
    CHECK( doc.scroll( view ).y == doctest::Approx( 180.0f ) );
    update();
    process( held_at( { 92.0f, 85.0f } ), 0.1f );   // 0.1 ごと
    CHECK( doc.scroll( view ).y == doctest::Approx( 270.0f ) );
    update();
    // つまみは 3 + 270/300×70 = 66 から 90。カーソル(85)に届いたので止まる
    process( held_at( { 92.0f, 85.0f } ), 0.1f );
    CHECK( doc.scroll( view ).y == doctest::Approx( 270.0f ) );
    update();
    process( held_at( { 92.0f, 95.0f } ), 0.1f );   // カーソルを下へ動かすと続く(端で止まる)
    CHECK( doc.scroll( view ).y == doctest::Approx( 300.0f ) );
    process( release_at( { 92.0f, 95.0f } ) );
    CHECK_FALSE( ui.capturing() );
    CHECK( count( event_type::release ) == 0 );

    // 上へ。離すと止まる
    update();
    process( press_at( { 92.0f, 5.0f } ) );
    CHECK( doc.scroll( view ).y == doctest::Approx( 210.0f ) );
    process( release_at( { 92.0f, 5.0f } ) );
    update();
    process( at( { 92.0f, 5.0f } ), 1.0f );
    CHECK( doc.scroll( view ).y == doctest::Approx( 210.0f ) );
}

TEST_CASE_FIXTURE( scroll_fixture, "スクロールバーの外は今までどおり。両方の向きにずらせるときは角を空ける" )
{
    process( click_at( { 50.0f, 50.0f } ) );
    CHECK( ui.clicked( content ) );

    layout_style wide = sized( 400, 400 );
    wide.flex_shrink = 0.0f;
    doc.set_layout( content, wide );
    update();
    const auto vertical = doc.scrollbar( view, 1 );
    const auto horizontal = doc.scrollbar( view, 0 );
    REQUIRE( vertical );
    REQUIRE( horizontal );
    CHECK( vertical->track.max.y == doctest::Approx( 97.0f - 13.0f ) );
    CHECK( horizontal->track.max.x == doctest::Approx( 97.0f - 13.0f ) );
    CHECK( horizontal->track.min.y == doctest::Approx( 87.0f ) );
    CHECK( doc.hit_test_scrollbar( { 50.0f, 92.0f } ).axis == 0 );
    CHECK_FALSE( doc.hit_test_scrollbar( { 92.0f, 92.0f } ).target.valid() );   // 角
}

TEST_CASE_FIXTURE( fixture, "interaction: 処理済みにしたイベントは問い合わせが見ない(コピーでもよい)" )
{
    const node a = doc.create( doc.root(), sized( 100.0f, 100.0f ) );
    doc.update( glm::vec2( 1000.0f ), 1.0f );
    ui.process( click_at( glm::vec2( 50.0f ) ), {}, 0.016f );
    REQUIRE( ui.clicked( a ) );
    const auto it = std::find_if( ui.events().begin(), ui.events().end(), []( const event& e ) { return e.type == event_type::click; } );
    REQUIRE( it != ui.events().end() );
    const event copy = *it;
    CHECK_FALSE( ui.handled( copy ) );
    ui.handle( copy );
    CHECK( ui.handled( *it ) );
    CHECK_FALSE( ui.clicked( a ) );
    CHECK_FALSE( ui.clicked( doc.root() ) );   // 先祖でも
    ui.process( at( glm::vec2( 50.0f ) ), {}, 0.016f );   // 次のフレームには残らない
    CHECK_FALSE( ui.handled( copy ) );

    // 右クリックの求め: 内側のウィジェットが取ったら外側には届かない
    platform::input_state right = at( glm::vec2( 50.0f ) );
    right.pointer_events.push_back( { mouse_button::right, true, glm::vec2( 50.0f ) } );
    right.pointer_events.push_back( { mouse_button::right, false, glm::vec2( 50.0f ) } );
    ui.process( right, {}, 0.016f );
    const auto request = ui.context_requested( a );
    REQUIRE( request );
    ui.handle( *request );
    CHECK_FALSE( ui.context_requested( doc.root() ) );
}

TEST_CASE_FIXTURE( fixture, "interaction を input_focus のレイヤーとして: ルートの上ではポインタを欲しがらず、要素の上と押したままでは欲しがる" )
{
    const node box = doc.create( doc.root(), sized( 100.0f, 100.0f ) );
    update();
    process( at( { 500.0f, 500.0f } ) );   // 何も無い所(ルート)
    CHECK_FALSE( ui.wants_pointer() );
    process( at( { 50.0f, 50.0f } ) );
    CHECK( ui.hovered( box ) );
    CHECK( ui.wants_pointer() );
    process( press_at( { 50.0f, 50.0f } ) );
    process( held_at( { 500.0f, 500.0f } ) );   // 押したまま外へ
    CHECK( ui.capturing() );
    CHECK( ui.wants_pointer() );
    process( release_at( { 500.0f, 500.0f } ) );
    process( at( { 500.0f, 500.0f } ) );
    CHECK_FALSE( ui.wants_pointer() );

    // キーボードは、文字の入力を受ける要素にフォーカスがある間だけ
    visual_style input = focusable_visual();
    const node plain = doc.create( doc.root(), sized( 50.0f, 50.0f ), focusable_visual() );
    input.text_input = true;
    const node field = doc.create( doc.root(), sized( 50.0f, 50.0f ), input );
    update();
    ui.set_focus( plain );
    CHECK_FALSE( ui.wants_keyboard() );
    ui.set_focus( field );
    CHECK( ui.wants_keyboard() );
    CHECK_FALSE( ui.text_input_area() );   // text_field が無ければ IME の位置は無い
    CHECK_FALSE( ui.committed_composition() );
}

TEST_CASE_FIXTURE( fixture, "右スティックと PageUp / PageDown: フォーカスを囲むスクロールする要素をずらす。無ければ見えている一番大きいもの" )
{
    const auto make_list = [ & ]( node parent, float w, float h, float content ) {
        layout_style l = sized( w, h );
        l.overflow = overflow::scroll;
        l.direction = flex_direction::column;
        l.flex_shrink = 0.0f;
        const node list = doc.create( parent, l );
        layout_style inside = sized( 20.0f, content );
        inside.flex_shrink = 0.0f;
        return std::pair( list, doc.create( list, inside, focusable_visual() ) );
    };
    const auto [ small_list, item ] = make_list( doc.root(), 100.0f, 100.0f, 400.0f );
    const auto [ article, paragraph ] = make_list( doc.root(), 300.0f, 200.0f, 1000.0f );
    doc.edit_visual( paragraph ).focusable = false;   // 選ぶ物の無い文章
    const node button = doc.create( doc.root(), sized( 20.0f, 20.0f ), focusable_visual() );
    update( 2.0f );
    const auto stick = [ & ]( glm::vec2 tilt, float dt = 0.1f ) {
        platform::gamepad_state p = pad( 0 );
        p.right_stick = tilt;
        process_pad( p, dt );
        update( 2.0f );
    };
    const auto page = [ & ]( key k ) {
        platform::input_state s = keys( { k } );
        s.text_events.push_back( { .type = platform::text_event::kind::key, .pressed_key = k } );
        process( s );
        update( 2.0f );
    };

    // フォーカスが無い・囲むものが無い: 一番大きい文章。速さは画面の倍率に依らない(論理ピクセル)
    stick( glm::vec2( 0.0f, -1.0f ) );
    CHECK( doc.scroll( article ).y == doctest::Approx( 100.0f ) );
    ui.set_focus( button, input_source::gamepad );
    stick( glm::vec2( 0.0f, 0.5f ) );
    CHECK( doc.scroll( article ).y == doctest::Approx( 50.0f ) );
    page( key::page_down );
    CHECK( doc.scroll( article ).y == doctest::Approx( 230.0f ) );   // 見えている 200 の 90%
    page( key::page_up );
    CHECK( doc.scroll( article ).y == doctest::Approx( 50.0f ) );
    CHECK( doc.scroll( small_list ).y == 0.0f );
    CHECK( ui.focused( button ) );   // フォーカスは動かない

    // フォーカスを囲む一覧をずらす
    ui.set_focus( item, input_source::pointer );
    stick( glm::vec2( 0.0f, -1.0f ) );
    CHECK( doc.scroll( small_list ).y == doctest::Approx( 100.0f ) );
    CHECK( doc.scroll( article ).y == doctest::Approx( 50.0f ) );

    // 使わない設定なら動かない
    ui.set_navigation( false, false );
    stick( glm::vec2( 0.0f, -1.0f ) );
    page( key::page_down );
    CHECK( doc.scroll( small_list ).y == doctest::Approx( 100.0f ) );
}
