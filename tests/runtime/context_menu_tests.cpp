// ui::context_menu と、interaction の右クリックのイベント

#include "ne/ui/context_menu.h"
#include "ne/ui/ui_root.h"
#include "support/pointer_input.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <format>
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
        l.flex_shrink = 0.0f;
        return l;
    }

    platform::input_state right_press_at( glm::vec2 p )
    {
        platform::input_state s = at( p );
        s.pointer_events.push_back( { mouse_button::right, true, p } );
        s.buttons_down.set( static_cast<u8>( mouse_button::right ) );
        return s;
    }

    platform::input_state right_release_at( glm::vec2 p )
    {
        platform::input_state s = at( p );
        s.pointer_events.push_back( { mouse_button::right, false, p } );
        return s;
    }

    platform::input_state right_click_at( glm::vec2 p )
    {
        platform::input_state s = right_press_at( p );
        s.pointer_events.push_back( { mouse_button::right, false, p } );
        s.buttons_down.reset();
        return s;
    }

    // キーを押した(text_events にも入れる。メニューはこちらを読む)
    platform::input_state keys( std::initializer_list<key> pressed, std::initializer_list<key> held = {}, glm::vec2 cursor = glm::vec2( 999.0f ) )
    {
        platform::input_state s = at( cursor );
        for( const key k : held )
        {
            s.keys_down.set( static_cast<u8>( k ) );
        }
        for( const key k : pressed )
        {
            s.keys_pressed.set( static_cast<u8>( k ) );
            s.keys_down.set( static_cast<u8>( k ) );
            s.text_events.push_back( { .type = platform::text_event::kind::key, .pressed_key = k } );
        }
        return s;
    }

    glm::vec2 center( const rect& r ) { return ( r.min + r.max ) * 0.5f; }

    enum : u32
    {
        id_cut = 1,
        id_copy,
        id_paste,
        id_wrap,
        id_by_name,
        id_by_kind,
        id_delete,
    };

    std::vector<menu_item> sample_items()
    {
        return {
            menu_item::action( id_cut, "切り取り", "Ctrl+X" ),
            menu_item::action( id_copy, "コピー", "Ctrl+C", false ),   // 使えない
            menu_item::action( id_paste, "貼り付け", "Ctrl+V" ),
            menu_item::divider(),
            menu_item::check( id_wrap, "折り返す", true ),
            menu_item::submenu( "並べ替え", { menu_item::action( id_by_name, "名前" ), menu_item::action( id_by_kind, "種類" ) } ),
            menu_item::divider(),
            menu_item::action( id_delete, "削除", "Del" ),
        };
    }

    struct fixture
    {
        text_system text;
        document doc{ text };
        interaction ui{ doc, { .smooth_scroll_time = 0.0f } };
        ui_root root{ text };
        ui_layer main_layer = root.add_layer( doc, ui, { .default_focus = true } );
        context_menu menu{ root, { .open_time = 0.0f } };
        node target;
        node other;

        fixture()
        {
            doc.edit_layout( doc.root() ).align_items = align::start;
            doc.edit_layout( doc.root() ).direction = flex_direction::column;
            visual_style v;
            v.focusable = true;
            target = doc.create( doc.root(), sized( 200.0f, 100.0f ), v );   // (0,0)-(200,100)
            other = doc.create( doc.root(), sized( 200.0f, 100.0f ), v );    // (0,100)-(200,200)
            update();
        }

        void update()
        {
            doc.update( glm::vec2( 1000.0f, 800.0f ), 1.0f );
            root.end_frame( glm::vec2( 1000.0f, 800.0f ), 1.0f );
        }

        // 1 フレーム: 振り分け → interaction → メニュー → レイアウト
        void begin( const platform::input_state& s, float dt = 0.016f, std::span<const platform::gamepad_state> pads = {} )
        {
            root.begin_frame( s, pads, dt );
            ui.process( root.input( main_layer ), root.gamepads( main_layer ), dt );
        }

        void frame( const platform::input_state& s, float dt = 0.016f, std::span<const platform::gamepad_state> pads = {} )
        {
            begin( s, dt, pads );
            menu.process();
            update();
        }

        std::size_t count( event_type type, node n = {} ) const
        {
            return static_cast<std::size_t>( std::count_if( ui.events().begin(), ui.events().end(), [ & ]( const event& e )
                                                            { return e.type == type && ( !n.valid() || e.target == n ); } ) );
        }

        rect row_box( std::size_t level, std::size_t index ) const { return menu.doc().bounds( menu.row( level, index ) ); }

        void open_at( glm::vec2 p, input_source source = input_source::pointer )
        {
            menu.open( sample_items(), p, source );
            update();
        }
    };
}

TEST_CASE_FIXTURE( fixture, "interaction: 右ボタンで押して離すと context_menu。動いたら共通の先祖、Shift+F10 とアプリケーションキーはフォーカスの要素" )
{
    frame( right_press_at( glm::vec2( 50.0f ) ) );
    CHECK( count( event_type::context_menu ) == 0 );   // 押しただけでは出ない
    frame( right_release_at( glm::vec2( 52.0f, 51.0f ) ) );
    REQUIRE( count( event_type::context_menu, target ) == 1 );
    const auto request = ui.context_requested( doc.root() );   // 先祖でも受け取れる
    REQUIRE( request );
    CHECK( request->target == target );
    CHECK( request->source == input_source::pointer );
    CHECK( request->position == glm::vec2( 52.0f, 51.0f ) );
    CHECK_FALSE( ui.context_requested( other ) );
    CHECK( count( event_type::click ) == 0 );   // 右ボタンはクリックにならない

    // 別の要素へ動かして離した: 共通の先祖(ルート)
    frame( right_press_at( glm::vec2( 50.0f ) ) );
    frame( right_release_at( glm::vec2( 50.0f, 150.0f ) ) );
    CHECK( count( event_type::context_menu, doc.root() ) == 1 );

    // キー: フォーカスのある要素の左下
    ui.set_focus( other, input_source::keyboard );
    frame( keys( { key::f10 }, { key::shift } ) );
    REQUIRE( count( event_type::context_menu, other ) == 1 );
    CHECK( ui.context_requested( other )->source == input_source::keyboard );
    CHECK( ui.context_requested( other )->position == glm::vec2( 0.0f, 200.0f ) );
    frame( keys( { key::f10 } ) );   // Shift なし
    CHECK( count( event_type::context_menu ) == 0 );
    frame( keys( { key::apps } ) );
    CHECK( count( event_type::context_menu, other ) == 1 );

    interaction off{ doc, { .context_menu_keys = false } };
    off.set_focus( other );
    off.process( keys( { key::apps } ), {}, 0.016f );
    CHECK_FALSE( off.context_requested( doc.root() ) );
}

TEST_CASE_FIXTURE( fixture, "context_menu: 開いた位置の右下に出し、乗ると強調し、離すと選んで閉じる" )
{
    open_at( glm::vec2( 300.0f, 200.0f ) );
    REQUIRE( menu.is_open() );
    const rect box = menu.doc().bounds( menu.panel( 0 ) );
    CHECK( box.min == glm::vec2( 300.0f, 200.0f ) );
    CHECK( box.width() >= 180.0f );
    CHECK( menu.doc().has_class( menu.panel( 0 ), "menu" ) );
    CHECK( ( menu.doc().state( menu.row( 0, 1 ) ) & state_bit::disabled ) != 0 );
    CHECK( ( menu.doc().state( menu.row( 0, 4 ) ) & state_bit::checked ) != 0 );
    // 見た目は組み込みのスタイルシート(状態の規則)
    CHECK( menu.doc().visual( menu.panel( 0 ) ).background.fill == color::rgba( 0x232737F8 ) );
    CHECK( menu.doc().visual( menu.row( 0, 1 ) ).text_color == color::rgba( 0xE8E8EE55 ) );
    CHECK( menu.doc().has_class( menu.row( 0, 5 ), "submenu" ) );
    CHECK( menu.doc().has_class( menu.row( 0, 3 ), "menu-separator" ) );
    CHECK( row_box( 0, 0 ).min.y == doctest::Approx( 205.0f ) );   // 枠線と内側の余白
    CHECK( row_box( 0, 0 ).height() == doctest::Approx( 26.0f ) );

    frame( at( center( row_box( 0, 0 ) ) ) );
    CHECK( menu.active( 0 ) == 0 );
    CHECK( ( menu.doc().state( menu.row( 0, 0 ) ) & state_bit::selected ) != 0 );
    CHECK( menu.doc().visual( menu.row( 0, 0 ) ).background.fill == color::rgba( 0x7F5AF0A8 ) );
    frame( at( center( row_box( 0, 1 ) ) ) );   // 使えない行は強調しない
    CHECK( menu.active( 0 ) == -1 );
    frame( click_at( center( row_box( 0, 1 ) ) ) );   // 選べない
    CHECK( menu.is_open() );
    CHECK_FALSE( menu.selected() );

    const glm::vec2 paste = center( row_box( 0, 2 ) );
    frame( press_at( paste ) );
    CHECK( menu.is_open() );
    frame( release_at( paste ) );
    CHECK( menu.selected() == id_paste );
    CHECK_FALSE( menu.is_open() );
    CHECK_FALSE( menu.doc().alive( menu.layer() ) );
    frame( at( paste ) );
    CHECK_FALSE( menu.selected() );   // 次のフレームには残らない
}

TEST_CASE_FIXTURE( fixture, "context_menu: 外を押すと閉じ、押した操作は下の要素に届く(block_outside なら届かない)。右ボタンで離しても選ぶ" )
{
    open_at( glm::vec2( 300.0f, 200.0f ) );
    CHECK( menu.contains( glm::vec2( 310.0f, 210.0f ) ) );
    CHECK_FALSE( menu.contains( glm::vec2( 50.0f ) ) );
    frame( press_at( glm::vec2( 50.0f ) ) );   // target の上
    CHECK_FALSE( menu.is_open() );
    CHECK( menu.dismissed() );
    CHECK( count( event_type::press, target ) == 1 );
    frame( release_at( glm::vec2( 50.0f ) ) );
    CHECK( count( event_type::click, target ) == 1 );

    // 別の所で右クリックすると、閉じてそこで開き直せる
    open_at( glm::vec2( 300.0f, 200.0f ) );
    frame( right_press_at( glm::vec2( 50.0f, 150.0f ) ) );
    CHECK_FALSE( menu.is_open() );
    frame( right_release_at( glm::vec2( 50.0f, 150.0f ) ) );
    CHECK( count( event_type::context_menu, other ) == 1 );

    context_menu blocking{ root, { .open_time = 0.0f, .block_outside = true } };
    blocking.open( sample_items(), glm::vec2( 300.0f, 200.0f ) );
    update();
    begin( press_at( glm::vec2( 50.0f ) ) );
    blocking.process();
    CHECK_FALSE( blocking.is_open() );
    CHECK( blocking.dismissed_outside() );
    CHECK( count( event_type::press ) == 0 );
    frame( release_at( glm::vec2( 50.0f ) ) );
    CHECK( count( event_type::click ) == 0 );
    CHECK( count( event_type::release ) == 0 );

    // 右ボタンで押して開いたまま、行の上で右ボタンを押して離す
    open_at( glm::vec2( 300.0f, 200.0f ) );
    frame( right_click_at( center( row_box( 0, 7 ) ) ) );
    CHECK( menu.selected() == id_delete );
    CHECK( count( event_type::context_menu ) == 0 );   // メニューの中では出さない
}

TEST_CASE_FIXTURE( fixture, "context_menu: キーボードで開くと先頭を選び、↑↓ は区切り線と使えない項目を飛ばして回る。Enter で決める" )
{
    open_at( glm::vec2( 300.0f, 200.0f ), input_source::keyboard );
    frame( at( glm::vec2( 999.0f ) ) );
    CHECK( menu.active( 0 ) == 0 );
    frame( keys( { key::down } ) );
    CHECK( menu.active( 0 ) == 2 );   // コピー(使えない)を飛ばす
    frame( keys( { key::down } ) );
    CHECK( menu.active( 0 ) == 4 );   // 区切り線を飛ばす
    frame( keys( { key::end } ) );
    CHECK( menu.active( 0 ) == 7 );
    frame( keys( { key::down } ) );
    CHECK( menu.active( 0 ) == 0 );   // 回る
    frame( keys( { key::up } ) );
    CHECK( menu.active( 0 ) == 7 );
    frame( keys( { key::home } ) );
    CHECK( menu.active( 0 ) == 0 );
    // 止まったカーソルの下の行で選び直さない
    frame( keys( {}, {}, glm::vec2( 999.0f ) ) );
    CHECK( menu.active( 0 ) == 0 );
    frame( keys( { key::enter } ) );
    CHECK( menu.selected() == id_cut );
    CHECK_FALSE( menu.is_open() );
}

TEST_CASE_FIXTURE( fixture, "context_menu: → で子のメニューを開いて先頭へ、← で閉じる、Esc は1段ずつ戻る" )
{
    open_at( glm::vec2( 300.0f, 200.0f ), input_source::keyboard );
    frame( keys( { key::down, key::down, key::down } ) );
    REQUIRE( menu.active( 0 ) == 5 );   // 並べ替え
    frame( keys( { key::right } ) );
    REQUIRE( menu.depth() == 2 );
    CHECK( menu.active( 1 ) == 0 );
    const rect parent = menu.doc().bounds( menu.panel( 0 ) );
    const rect child = menu.doc().bounds( menu.panel( 1 ) );
    CHECK( child.min.x == doctest::Approx( parent.max.x - 2.0f ) );   // 右に少し重ねて
    CHECK( menu.doc().bounds( menu.row( 1, 0 ) ).min.y == doctest::Approx( row_box( 0, 5 ).min.y ) );   // 所有者の行に揃える
    frame( keys( { key::left } ) );
    CHECK( menu.depth() == 1 );
    CHECK( menu.active( 0 ) == 5 );
    frame( keys( { key::enter } ) );   // 子のメニューなら開く
    REQUIRE( menu.depth() == 2 );
    frame( keys( { key::down } ) );
    CHECK( menu.active( 1 ) == 1 );
    frame( keys( { key::escape } ) );
    CHECK( menu.depth() == 1 );
    CHECK( menu.is_open() );
    frame( keys( { key::escape } ) );
    CHECK_FALSE( menu.is_open() );
    CHECK( menu.dismissed() );
    CHECK_FALSE( menu.selected() );
}

TEST_CASE_FIXTURE( fixture, "context_menu: 画面の端では反対側に出し、子のメニューも入る向きへ" )
{
    open_at( glm::vec2( 950.0f, 760.0f ) );
    const rect box = menu.doc().bounds( menu.panel( 0 ) );
    CHECK( box.max.x == doctest::Approx( 950.0f ) );   // 左へ
    CHECK( box.max.y == doctest::Approx( 760.0f ) );   // 上へ
    CHECK( box.min.y >= 6.0f );
    // 子のメニュー: 右に入らないので左
    frame( click_at( center( row_box( 0, 5 ) ) ) );
    REQUIRE( menu.depth() == 2 );
    const rect child = menu.doc().bounds( menu.panel( 1 ) );
    CHECK( child.max.x == doctest::Approx( box.min.x + 2.0f ) );
    CHECK( child.max.y <= 800.0f - 6.0f );

    // 高さが入らなければ縮めてスクロール
    std::vector<menu_item> many;
    for( u32 i = 0; i < 60; ++i )
    {
        many.push_back( menu_item::action( 100 + i, "項目" ) );
    }
    menu.open( std::move( many ), glm::vec2( 10.0f, 10.0f ) );
    update();
    const rect tall = menu.doc().bounds( menu.panel( 0 ) );
    CHECK( tall.min.y >= 6.0f );
    CHECK( tall.max.y <= 800.0f - 6.0f + 0.01f );
    CHECK( menu.doc().scroll_range( menu.panel( 0 ) ).y > 0.0f );
}

TEST_CASE_FIXTURE( fixture, "context_menu: 子のメニューは乗ってから開く(押せばすぐ)。別の行に乗ると遅れて閉じる" )
{
    open_at( glm::vec2( 300.0f, 200.0f ) );
    const glm::vec2 sort = center( row_box( 0, 5 ) );
    frame( at( sort ), 0.11f );
    CHECK( menu.depth() == 1 );
    frame( at( sort ), 0.11f );
    frame( at( sort ), 0.11f );
    CHECK( menu.depth() == 1 );
    frame( at( sort ), 0.11f );   // 0.3 秒を超えた
    REQUIRE( menu.depth() == 2 );
    CHECK( menu.active( 1 ) == -1 );   // マウスで開いたら選ばない

    // 子のメニューの上: 所有者を強調したまま
    frame( at( center( menu.doc().bounds( menu.row( 1, 1 ) ) ) ) );
    CHECK( menu.active( 0 ) == 5 );
    CHECK( menu.active( 1 ) == 1 );
    frame( click_at( center( menu.doc().bounds( menu.row( 1, 1 ) ) ) ) );
    CHECK( menu.selected() == id_by_kind );
    CHECK_FALSE( menu.is_open() );

    // 押せばすぐ開く。子のメニューから離れる向き(真下の行)へ動かすと、強調はすぐ移り、子のメニューは少し残ってから閉じる
    open_at( glm::vec2( 300.0f, 200.0f ) );
    frame( click_at( center( row_box( 0, 5 ) ) ) );
    REQUIRE( menu.depth() == 2 );
    frame( at( center( row_box( 0, 5 ) ) + glm::vec2( 0.0f, 6.0f ) ), 0.016f );
    const glm::vec2 below = center( row_box( 0, 7 ) );
    frame( at( below ), 0.016f );
    CHECK( menu.active( 0 ) == 7 );
    CHECK( menu.depth() == 2 );
    frame( at( below ), 0.1f );
    CHECK( menu.depth() == 2 );
    frame( at( below ), 0.1f );   // 0.15 秒を超えた
    CHECK( menu.depth() == 1 );
    CHECK( menu.active( 0 ) == 7 );

    // 閉じる前に所有者の行へ戻れば閉じない
    frame( click_at( center( row_box( 0, 5 ) ) ) );
    REQUIRE( menu.depth() == 2 );
    frame( at( center( row_box( 0, 4 ) ) ), 0.05f );
    CHECK( menu.active( 0 ) == 4 );
    frame( at( center( row_box( 0, 5 ) ) ), 0.05f );
    frame( at( center( row_box( 0, 5 ) ) ), 0.3f );
    CHECK( menu.depth() == 2 );
    CHECK( menu.active( 0 ) == 5 );
}

TEST_CASE_FIXTURE( fixture, "context_menu: 子のメニューへ斜めに動かしている間は、途中の行で切り替えない(安全な三角形)" )
{
    open_at( glm::vec2( 300.0f, 200.0f ) );
    frame( click_at( glm::vec2( 320.0f, center( row_box( 0, 5 ) ).y ) ) );   // 並べ替えの左の方
    REQUIRE( menu.depth() == 2 );
    const rect child = menu.doc().bounds( menu.panel( 1 ) );
    const rect below = row_box( 0, 7 );   // 下の行(削除)
    // 子のメニューの左下の角へ向かって、下の行を斜めに横切る
    const glm::vec2 start( 320.0f, center( row_box( 0, 5 ) ).y );
    const glm::vec2 goal( child.min.x + 5.0f, child.max.y - 5.0f );
    REQUIRE( goal.y > below.min.y );
    bool crossed = false;
    for( int i = 1; i <= 12; ++i )
    {
        const glm::vec2 p = glm::mix( start, goal, static_cast<float>( i ) / 12.0f );
        frame( at( p ), 0.05f );   // ゆっくり(合わせて 0.6 秒。止まらない間は待つ時間も進めない)
        crossed |= p.y > below.min.y && p.x < child.min.x;
        CHECK( menu.depth() == 2 );
        if( p.x < child.min.x )
        {
            CHECK( menu.active( 0 ) == 5 );   // 所有者の強調のまま
        }
    }
    CHECK( crossed );
    CHECK( menu.depth() == 2 );

    // 三角形の外へ(左へ戻る)動かすと、乗った行に切り替わり、子のメニューは少し残ってから閉じる
    frame( at( center( below ) ), 0.016f );
    CHECK( menu.active( 0 ) == 7 );
    frame( at( center( below ) ), 0.2f );
    CHECK( menu.depth() == 1 );

    // 三角形の中で別の行に止まったら、submenu_delay 秒たってから切り替える
    frame( click_at( glm::vec2( 320.0f, center( row_box( 0, 5 ) ).y ) ) );
    REQUIRE( menu.depth() == 2 );
    const glm::vec2 stop = glm::mix( start, goal, 0.75f );   // 下の行の上
    REQUIRE( stop.y > below.min.y );
    REQUIRE( stop.x < child.min.x );
    frame( at( glm::mix( start, goal, 0.4f ) ), 0.016f );
    frame( at( stop ), 0.016f );
    CHECK( menu.depth() == 2 );
    CHECK( menu.active( 0 ) == 5 );   // 向かっている間は所有者の強調のまま
    frame( at( stop ), 0.1f );        // 止まった: 強調は移り、少し残す
    CHECK( menu.active( 0 ) == 7 );
    CHECK( menu.depth() == 2 );
    frame( at( stop ), 0.1f );
    CHECK( menu.depth() == 1 );
}

TEST_CASE_FIXTURE( fixture, "context_menu: ゲームパッドの十字キー(押し続けると繰り返す)、A で決め、B で戻る" )
{
    open_at( glm::vec2( 300.0f, 200.0f ), input_source::gamepad );
    platform::gamepad_states pads{};
    pads[ 0 ].connected = true;
    pads[ 0 ].buttons = static_cast<u16>( gamepad_button::dpad_down );
    frame( at( glm::vec2( 999.0f ) ), 0.016f, pads );
    CHECK( menu.active( 0 ) == 2 );
    frame( at( glm::vec2( 999.0f ) ), 0.2f, pads );
    CHECK( menu.active( 0 ) == 2 );   // まだ繰り返さない
    frame( at( glm::vec2( 999.0f ) ), 0.2f, pads );
    CHECK( menu.active( 0 ) == 4 );
    pads[ 0 ].buttons = static_cast<u16>( gamepad_button::dpad_right );   // 折り返すには子のメニューが無い
    frame( at( glm::vec2( 999.0f ) ), 0.016f, pads );
    CHECK( menu.depth() == 1 );
    pads[ 0 ].buttons = 0;
    pads[ 0 ].pressed_buttons = static_cast<u16>( gamepad_button::b );
    frame( at( glm::vec2( 999.0f ) ), 0.016f, pads );
    CHECK_FALSE( menu.is_open() );

    open_at( glm::vec2( 300.0f, 200.0f ), input_source::gamepad );
    pads[ 0 ].pressed_buttons = static_cast<u16>( gamepad_button::a );
    frame( at( glm::vec2( 999.0f ) ), 0.016f, pads );
    CHECK( menu.selected() == id_cut );
}

TEST_CASE_FIXTURE( fixture, "context_menu: 中身を替える(同じなら作り直さない)、開く演出" )
{
    open_at( glm::vec2( 300.0f, 200.0f ) );
    const node before = menu.row( 0, 0 );
    menu.set_items( sample_items() );
    CHECK( menu.row( 0, 0 ) == before );
    std::vector<menu_item> changed = sample_items();
    changed[ 4 ].checked = false;
    menu.set_items( changed );
    CHECK( menu.row( 0, 0 ) != before );
    update();
    CHECK_FALSE( ( menu.doc().state( menu.row( 0, 4 ) ) & state_bit::checked ) != 0 );
    CHECK( menu.doc().bounds( menu.panel( 0 ) ).min == glm::vec2( 300.0f, 200.0f ) );

    context_menu slow{ root, { .open_time = 0.1f } };
    menu.close();
    slow.open( sample_items(), glm::vec2( 300.0f, 200.0f ) );
    slow.doc().update( glm::vec2( 1000.0f, 800.0f ), 1.0f );   // 並べた同じ update() の中で置き、そこから演出を始める
    CHECK( slow.doc().visual( slow.panel( 0 ) ).opacity <= 0.01f );
    CHECK( slow.doc().bounds( slow.panel( 0 ) ).min == glm::vec2( 300.0f, 200.0f ) );
    const auto step = [ & ]( float dt ) {
        begin( at( glm::vec2( 999.0f ) ), dt );
        slow.process();
        update();
    };
    step( 0.0f );
    CHECK( slow.animating() );
    CHECK( root.animating() );
    step( 0.05f );
    const float half = slow.doc().visual( slow.panel( 0 ) ).opacity;
    CHECK( half > 0.3f );
    CHECK( half < 1.0f );
    CHECK( slow.doc().visual( slow.panel( 0 ) ).transform.scale.x < 1.0f );
    step( 0.1f );
    CHECK( slow.doc().visual( slow.panel( 0 ) ).opacity == 1.0f );
    CHECK_FALSE( slow.animating() );
}

TEST_CASE_FIXTURE( fixture, "context_menu: アプリのスタイルシートをポップアップのレイヤーに重ねると地の色が替わる(レイヤーは詳しさより先なので :selected もアプリが決める)" )
{
    style_sheet theme_sheet;
    parse_style_sheet( ".menu { background: #102030; } .menu-item { background: #ff000040; } .menu-shortcut { color: #00ff00; }", theme_sheet, "theme.nss" );
    root.add_style_sheet( theme_sheet );
    open_at( glm::vec2( 300.0f, 200.0f ) );
    CHECK( menu.doc().visual( menu.panel( 0 ) ).background.fill == color::rgb( 0x102030 ) );
    CHECK( menu.doc().visual( menu.panel( 0 ) ).background.radius.top_left == 8.0f );   // 書かない項目は組み込みのまま
    CHECK( menu.doc().visual( menu.row( 0, 2 ) ).background.fill == color::rgba( 0xFF000040 ) );
    frame( at( center( row_box( 0, 2 ) ) ) );
    CHECK( menu.doc().visual( menu.row( 0, 2 ) ).background.fill == color::rgba( 0xFF000040 ) );   // アプリの .menu-item がウィジェットの :selected に勝つ
    root.remove_style_sheet( theme_sheet );
    frame( at( center( row_box( 0, 2 ) ) ) );
    CHECK( menu.doc().visual( menu.panel( 0 ) ).background.fill == color::rgba( 0x232737F8 ) );
}

TEST_CASE_FIXTURE( fixture, "context_menu: 画面に入りきらずずらせるときだけ、スクロールバーの分を右に空ける(行の背景を重ねない)" )
{
    open_at( glm::vec2( 300.0f, 200.0f ) );
    REQUIRE( menu.is_open() );
    CHECK_FALSE( menu.doc().layout( menu.panel( 0 ) ).scrollbar_gutter );   // 入る: 空けない
    menu.close();
    update();

    std::vector<menu_item> many;
    for( u32 i = 0; i < 60; ++i )   // 26px × 60 は 800px に入らない
    {
        many.push_back( menu_item::action( i + 1, std::format( "item {}", i ) ) );
    }
    menu.open( many, glm::vec2( 300.0f, 10.0f ) );
    update();
    REQUIRE( menu.is_open() );
    CHECK( menu.doc().layout( menu.panel( 0 ) ).scrollbar_gutter );
    CHECK( menu.doc().scroll_range( menu.panel( 0 ) ).y > 0.0f );
    const std::optional<scrollbar_parts> bar = menu.doc().scrollbar( menu.panel( 0 ), 1 );
    REQUIRE( bar );
    CHECK( row_box( 0, 0 ).max.x <= bar->track.min.x );
    CHECK( menu.doc().bounds( menu.panel( 0 ) ).max.y <= 800.0f );   // 画面に入る
}
