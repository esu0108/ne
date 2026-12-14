// ui::menu_bar と、context_menu のアクセスキー・避ける四角

#include "ne/ui/menu_bar.h"
#include "ne/ui/ui_root.h"
#include "support/pointer_input.h"

#include <doctest/doctest.h>

#include <vector>

using namespace ne;
using namespace ne::ui;
using namespace ne::test;
using platform::key;

namespace
{
    constexpr glm::vec2 viewport( 1000.0f, 800.0f );

    enum : u32
    {
        id_new = 1,
        id_open,
        id_recent_a,
        id_recent_b,
        id_quit,
        id_debug,
        id_grid,
        id_about,
        id_save,
        id_settings,
        id_search,
    };

    std::vector<menu_bar_item> sample_bar()
    {
        return {
            { "ファイル(&F)",
              { menu_item::action( id_new, "新規(&N)", "Ctrl+N" ), menu_item::action( id_open, "開く(&O)" ), menu_item::divider(),
                menu_item::submenu( "最近(&R)", { menu_item::action( id_recent_a, "a" ), menu_item::action( id_recent_b, "b" ) } ),
                menu_item::action( id_quit, "終了(&X)", "Alt+F4" ) } },
            { "表示(&V)", { menu_item::check( id_debug, "デバッグ(&D)", true ), menu_item::action( id_grid, "格子(&G)" ) } },
            { "無効(&Z)", { menu_item::action( 99, "x" ) }, false },
            { "ヘルプ(&H)", { menu_item::action( id_about, "情報(&A)" ) } },
        };
    }

    // キーを押した(text_events にも入れる)。alt なら Alt を押しながら
    platform::input_state keys( std::initializer_list<key> pressed, bool alt = false, bool shift = false )
    {
        platform::input_state s = at( glm::vec2( 999.0f, 790.0f ) );
        if( alt )
        {
            s.keys_down.set( static_cast<u8>( key::alt ) );
        }
        if( shift )
        {
            s.keys_down.set( static_cast<u8>( key::shift ) );
        }
        for( const key k : pressed )
        {
            s.keys_pressed.set( static_cast<u8>( k ) );
            s.keys_down.set( static_cast<u8>( k ) );
            s.text_events.push_back( { .type = platform::text_event::kind::key, .pressed_key = k, .shift = shift, .alt = alt } );
        }
        return s;
    }

    glm::vec2 center( const rect& r ) { return ( r.min + r.max ) * 0.5f; }

    struct fixture
    {
        text_system text;
        document doc{ text };
        interaction ui{ doc, { .smooth_scroll_time = 0.0f } };
        ui_root root{ text };
        ui_layer main_layer = root.add_layer( doc, ui, { .default_focus = true } );
        node strip;
        node below;
        menu_bar bar;

        static node make_strip( document& d )
        {
            d.edit_layout( d.root() ).direction = flex_direction::column;
            d.edit_layout( d.root() ).align_items = align::start;
            layout_style l;
            l.width = length::px( 1000.0f );
            l.height = length::px( 30.0f );
            l.flex_shrink = 0.0f;
            l.padding.left = 20.0f;   // 画面の端から空ける(メニューが端の余白でずれないように)
            return d.create( d.root(), l );
        }

        fixture() : strip( make_strip( doc ) ), bar( root, main_layer, strip, { .menu = { .open_time = 0.0f } } )
        {
            layout_style l;
            l.width = length::px( 400.0f );
            l.height = length::px( 300.0f );
            visual_style v;
            v.focusable = true;
            below = doc.create( doc.root(), l, v );   // (0,30)-(400,330)
            bar.set_items( sample_bar() );
            update();
        }

        void update()
        {
            doc.update( viewport, 1.0f );
            root.end_frame( viewport, 1.0f );
        }

        void frame( const platform::input_state& s, float dt = 0.016f )
        {
            root.begin_frame( s, {}, dt );
            ui.process( root.input( main_layer ), root.gamepads( main_layer ), dt );
            bar.process();
            update();
        }

        void tap_alt()
        {
            platform::input_state down = at( glm::vec2( 999.0f, 790.0f ) );
            down.keys_down.set( static_cast<u8>( key::alt ) );
            down.keys_pressed.set( static_cast<u8>( key::alt ) );
            down.text_events.push_back( { .type = platform::text_event::kind::key, .pressed_key = key::alt, .alt = true } );
            frame( down );
            frame( at( glm::vec2( 999.0f, 790.0f ) ) );
        }

        rect item_box( std::size_t i ) const { return doc.bounds( bar.item( i ) ); }
        rect row_box( std::size_t level, std::size_t i ) { return bar.menu().doc().bounds( bar.menu().row( level, i ) ); }
    };
}

TEST_CASE( "parse_access_label: & の次の字に下線、&& は &、英数字でなければ字だけ" )
{
    const access_label a = parse_access_label( "ファイル(&F)" );
    CHECK( a.text == "ファイル(F)" );
    CHECK( a.markup == "ファイル(<u>F</u>)" );
    CHECK( a.key == 'F' );
    CHECK( parse_access_label( "&open" ).key == 'O' );
    CHECK( parse_access_label( "A && B" ).text == "A & B" );
    CHECK( parse_access_label( "A && B" ).key == 0 );
    CHECK( parse_access_label( "a<b &c" ).markup == "a<<b <u>c</u>" );
    CHECK( parse_access_label( "&あ" ).text == "あ" );   // 英数字でない字はアクセスキーにしない(& は消す)
    CHECK( parse_access_label( "&あ" ).key == 0 );
    CHECK( parse_access_label( "&1 番" ).key == '1' );
}

TEST_CASE_FIXTURE( fixture, "menu_bar: 押すと項目の下に開き、もう一度押すと閉じる。開いている間は乗るだけで替わる" )
{
    CHECK( doc.has_class( bar.root(), "menu-bar" ) );
    CHECK( ( doc.state( bar.item( 2 ) ) & state_bit::disabled ) != 0 );
    const rect file = item_box( 0 );
    CHECK( file.min.y == doctest::Approx( 4.0f ) );   // 帯の上下から 4 空ける
    CHECK( file.max.y == doctest::Approx( 26.0f ) );
    frame( click_at( center( file ) ) );
    REQUIRE( bar.is_open() );
    CHECK( bar.open_index() == 0 );
    CHECK( bar.wants_keyboard() );
    CHECK( doc.has_class( bar.item( 0 ), "open" ) );
    CHECK( bar.menu().doc().bounds( bar.menu().panel( 0 ) ).min == glm::vec2( file.min.x, file.max.y ) );
    CHECK( bar.menu().active( 0 ) == -1 );   // マウスで開いたら選ばない
    CHECK_FALSE( bar.showing_access_keys() );
    CHECK( bar.contains( center( file ) ) );
    CHECK( bar.contains( center( row_box( 0, 0 ) ) ) );

    // 乗るだけで替わる(使えない項目には替わらない)
    frame( at( center( item_box( 1 ) ) ) );
    CHECK( bar.open_index() == 1 );
    frame( at( center( item_box( 2 ) ) ) );
    CHECK( bar.open_index() == 1 );
    frame( at( center( item_box( 3 ) ) ) );
    CHECK( bar.open_index() == 3 );

    // もう一度押すと閉じる
    frame( click_at( center( item_box( 3 ) ) ) );
    CHECK_FALSE( bar.is_open() );
    CHECK_FALSE( bar.active() );
    CHECK_FALSE( root.keyboard_captured( main_layer ) );
    // 閉じている間は乗っても開かない(強調だけ)
    frame( at( center( item_box( 1 ) ) ) );
    CHECK_FALSE( bar.is_open() );
    CHECK( ( doc.state( bar.item( 1 ) ) & state_bit::selected ) != 0 );
    CHECK( doc.visual( bar.item( 1 ) ).background.fill == color::rgba( 0xFFFFFF1A ) );
    frame( click_at( center( item_box( 2 ) ) ) );   // 使えない
    CHECK_FALSE( bar.is_open() );
}

TEST_CASE_FIXTURE( fixture, "menu_bar: 選ぶと selected、外を押すと閉じて下の要素に届く" )
{
    frame( click_at( center( item_box( 1 ) ) ) );
    frame( click_at( center( row_box( 0, 1 ) ) ) );
    CHECK( bar.selected() == id_grid );
    CHECK_FALSE( bar.is_open() );
    CHECK_FALSE( bar.active() );

    frame( click_at( center( item_box( 0 ) ) ) );
    REQUIRE( bar.is_open() );
    frame( press_at( glm::vec2( 300.0f, 300.0f ) ) );   // below の上(メニューの外)
    CHECK_FALSE( bar.is_open() );
    CHECK_FALSE( bar.active() );
    CHECK( ui.focus() == below );
    frame( release_at( glm::vec2( 300.0f, 300.0f ) ) );
    CHECK( ui.clicked( below ) );
}

TEST_CASE_FIXTURE( fixture, "menu_bar: Alt を押して離すと選んだ状態。← → で移り、Enter で開いて先頭、Esc で戻る" )
{
    tap_alt();
    REQUIRE( bar.active() );
    CHECK_FALSE( bar.is_open() );
    CHECK( bar.hot() == 0 );
    CHECK( bar.showing_access_keys() );
    CHECK( doc.text( doc.first_child( bar.item( 0 ) ) ) == "ファイル(F)" );
    CHECK( root.keyboard_captured( main_layer ) );
    CHECK_FALSE( root.keyboard_free() );

    frame( keys( { key::right } ) );
    CHECK( bar.hot() == 1 );
    frame( keys( { key::right } ) );
    CHECK( bar.hot() == 3 );   // 使えない項目を飛ばす
    frame( keys( { key::right } ) );
    CHECK( bar.hot() == 0 );   // 回る
    frame( keys( { key::left } ) );
    CHECK( bar.hot() == 3 );
    frame( keys( { key::enter } ) );
    REQUIRE( bar.is_open() );
    CHECK( bar.open_index() == 3 );
    CHECK( bar.menu().active( 0 ) == 0 );
    CHECK( bar.showing_access_keys() );
    frame( keys( { key::escape } ) );
    CHECK_FALSE( bar.is_open() );
    CHECK( bar.active() );   // メニューバーを選んだ状態に戻る
    CHECK( bar.hot() == 3 );
    CHECK( root.keyboard_captured( main_layer ) );
    frame( keys( { key::escape } ) );
    CHECK_FALSE( bar.active() );
    CHECK_FALSE( root.keyboard_captured( main_layer ) );
    CHECK_FALSE( bar.showing_access_keys() );

    // 選んだ状態で外を押すと抜け、押した操作は下に届く
    tap_alt();
    REQUIRE( bar.active() );
    frame( press_at( glm::vec2( 300.0f, 300.0f ) ) );
    CHECK_FALSE( bar.active() );
    CHECK( ui.focus() == below );

    // もう一度 Alt で抜ける・F10 でも入る(Shift+F10 は右クリックのメニュー)
    tap_alt();
    CHECK( bar.active() );
    tap_alt();
    CHECK_FALSE( bar.active() );
    frame( keys( { key::f10 } ) );
    CHECK( bar.active() );
    frame( keys( { key::f10 } ) );
    CHECK_FALSE( bar.active() );
    frame( keys( { key::f10 }, false, true ) );
    CHECK_FALSE( bar.active() );
}

TEST_CASE_FIXTURE( fixture, "menu_bar: Alt と一緒にほかのキーを押したら選んだ状態にしない。Alt+文字でその項目を開く" )
{
    platform::input_state alt_f4 = keys( { key::f4 }, true );
    alt_f4.keys_pressed.set( static_cast<u8>( key::alt ) );
    frame( alt_f4 );
    frame( at( glm::vec2( 999.0f, 790.0f ) ) );
    CHECK_FALSE( bar.active() );

    frame( keys( { key::v }, true ) );
    REQUIRE( bar.is_open() );
    CHECK( bar.open_index() == 1 );
    CHECK( bar.menu().active( 0 ) == 0 );
    frame( at( glm::vec2( 999.0f, 790.0f ) ) );   // Alt を離しても開いたまま(文字を押したので)
    CHECK( bar.is_open() );
    frame( keys( { key::z }, true ) );   // 使えない項目は開かない(開いているメニューの字としても無い)
    CHECK( bar.open_index() == 1 );
}

TEST_CASE_FIXTURE( fixture, "menu_bar: 一番外のメニューで ← → は隣のメニューへ。子のメニューの項目の → は開く" )
{
    frame( keys( { key::f }, true ) );
    REQUIRE( bar.open_index() == 0 );
    frame( keys( { key::left } ) );
    CHECK( bar.open_index() == 3 );   // 回る(使えない項目は飛ばす)
    CHECK( bar.menu().active( 0 ) == 0 );
    frame( keys( { key::right } ) );   // 子のメニューの無い項目
    CHECK( bar.open_index() == 0 );
    frame( keys( { key::down, key::down } ) );
    REQUIRE( bar.menu().active( 0 ) == 3 );   // 最近(子のメニュー)
    frame( keys( { key::right } ) );
    CHECK( bar.open_index() == 0 );
    REQUIRE( bar.menu().depth() == 2 );
    frame( keys( { key::left } ) );   // 子のメニューを閉じるだけ
    CHECK( bar.menu().depth() == 1 );
    CHECK( bar.open_index() == 0 );
    frame( keys( { key::left } ) );
    CHECK( bar.open_index() == 3 );
}

TEST_CASE_FIXTURE( fixture, "context_menu: 文字キーでアクセスキーの項目を決める。同じ字が無ければ先頭の字で順に選ぶ" )
{
    frame( keys( { key::f }, true ) );
    REQUIRE( bar.is_open() );
    // アクセスキーの下線(キーで開いたので出す)
    CHECK( bar.menu().doc().text( bar.menu().doc().next_sibling( bar.menu().doc().first_child( bar.menu().row( 0, 1 ) ) ) ) == "開く(O)" );   // マークの canvas の次が文字
    frame( keys( { key::o } ) );
    CHECK( bar.selected() == id_open );
    CHECK_FALSE( bar.active() );

    frame( keys( { key::f }, true ) );
    frame( keys( { key::r } ) );   // 子のメニュー: 開くだけ
    CHECK( bar.menu().depth() == 2 );
    CHECK( bar.menu().active( 1 ) == 0 );
    frame( keys( { key::b } ) );   // 子のメニューの中の先頭の字
    CHECK( bar.menu().active( 1 ) == 1 );
    CHECK( bar.is_open() );

    // 先頭の字(アクセスキーの無い項目)は順に選ぶ
    context_menu menu{ root, { .open_time = 0.0f } };
    bar.close();
    menu.open( { menu_item::action( id_save, "Save" ), menu_item::action( id_settings, "settings" ), menu_item::action( id_search, "&Find" ) },
               glm::vec2( 500.0f, 400.0f ), input_source::keyboard );
    update();
    const auto press = [ & ]( key k ) {
        const platform::input_state s = keys( { k } );
        root.begin_frame( s, {}, 0.016f );
        ui.process( root.input( main_layer ), {}, 0.016f );
        menu.process();
    };
    REQUIRE( menu.active( 0 ) == 0 );
    press( key::s );
    CHECK( menu.active( 0 ) == 1 );
    press( key::s );
    CHECK( menu.active( 0 ) == 0 );
    CHECK( menu.is_open() );
    press( key::f );
    CHECK( menu.selected() == id_search );
}

TEST_CASE( "menu_bar: 画面の下の帯ならメニューを項目の上に出す" )
{
    text_system text;
    document doc{ text };
    interaction input{ doc };
    ui_root root{ text };
    const ui_layer layer = root.add_layer( doc, input );
    layout_style l;
    l.position = position::absolute;
    l.inset = { 0.0f, 770.0f, 0.0f, 0.0f };
    l.width = length::px( 1000.0f );
    l.height = length::px( 30.0f );
    l.padding.left = 20.0f;
    const node strip = doc.create( doc.root(), l );
    menu_bar bar( root, layer, strip, { .menu = { .open_time = 0.0f } } );
    bar.set_items( sample_bar() );
    doc.update( viewport, 1.0f );
    const rect file = doc.bounds( bar.item( 0 ) );
    const platform::input_state click = click_at( center( file ) );
    root.begin_frame( click, {}, 0.016f );
    input.process( root.input( layer ), {}, 0.016f );
    bar.process();
    doc.update( viewport, 1.0f );
    root.end_frame( viewport, 1.0f );
    REQUIRE( bar.is_open() );
    const rect box = bar.menu().doc().bounds( bar.menu().panel( 0 ) );
    CHECK( box.max.y == doctest::Approx( file.min.y ) );   // 項目の上端に合わせる(重ねない)
    CHECK( box.min.x == doctest::Approx( file.min.x ) );
}
