// ui::style_sheet: セレクター、規則の重ね方、状態、先祖の条件、文字の色の受け継ぎ、並べ直しを減らすこと。

#include "ne/ui/interaction.h"
#include "ne/ui/style_sheet.h"

#include <doctest/doctest.h>

#include <vector>

using namespace ne;
using namespace ne::ui;

namespace
{
    layout_style sized( float w, float h )
    {
        layout_style l;
        l.width = length::px( w );
        l.height = length::px( h );
        return l;
    }

    struct fixture
    {
        text_system text;
        document doc{ text };
        style_sheet sheet;

        fixture()
        {
            doc.edit_layout( doc.root() ).align_items = align::start;
            doc.set_style_sheet( &sheet );
        }

        void update() { doc.update( glm::vec2( 1000.0f ), 1.0f ); }
    };
}

TEST_CASE( "スタイルの差分: 書いた項目だけをコピーする(入れ子の項目、文字の項目は文字の要素だけ)。merge は後が勝つ" )
{
    style_patch patch;
    patch.padding_left( 3.0f ).text_color( color::rgb( 0xff0000 ) ).font_size( 30.0f );
    CHECK( patch.has( style_property::padding_left ) );
    CHECK_FALSE( patch.has( style_property::padding_top ) );

    layout_style layout;
    layout.padding.top = 7.0f;
    visual_style visual;
    text_content text;
    text.size = 12.0f;
    patch.apply( layout, visual, nullptr );
    CHECK( layout.padding.left == 3.0f );
    CHECK( layout.padding.top == 7.0f );   // 同じ入れ子の別の項目はそのまま
    CHECK( visual.text_color->r == 255 );
    patch.apply( layout, visual, &text );
    CHECK( text.size == 30.0f );

    style_patch later;
    later.font_size( 40.0f ).grid_row( {} );
    patch.merge( later );
    CHECK( patch.has( style_property::grid_row ) );
    patch.apply( layout, visual, &text );
    CHECK( text.size == 40.0f );

    // 集合は入っている項目だけを番号の順に回る
    style_property_set set;
    set.insert( style_property::text_decoration_color );
    set.insert( style_property::display );
    set.insert( style_property::opacity );
    std::vector<style_property> visited;
    set.for_each( [ & ]( style_property p ) { visited.push_back( p ); } );
    CHECK( visited == std::vector{ style_property::display, style_property::opacity, style_property::text_decoration_color } );
    CHECK_FALSE( set.empty() );
    CHECK( style_property_set{}.empty() );
}

TEST_CASE( "セレクター: クラス・状態・先祖。詳しさはクラスと状態の数" )
{
    const auto s = parse_selector( ".panel:hover  .card.big:focus-visible" );
    REQUIRE( s );
    REQUIRE( s->parts.size() == 2 );
    CHECK( s->parts[ 0 ].classes == std::vector<u32>{ class_id( "panel" ) } );
    CHECK( s->parts[ 0 ].states == state_bit::hover );
    CHECK( s->parts[ 1 ].classes.size() == 2 );
    CHECK( s->parts[ 1 ].states == state_bit::focus_visible );
    CHECK( s->specificity == 5 );
    CHECK( parse_selector( ":active" )->parts[ 0 ].states == state_bit::pressed );
    CHECK( parse_selector( ":state3" )->parts[ 0 ].states == state_bit::custom( 3 ) );
    CHECK( parse_selector( "*" )->specificity == 0 );

    std::string error;
    CHECK_FALSE( parse_selector( ".a + .b", &error ) );
    CHECK_FALSE( error.empty() );
    CHECK_FALSE( parse_selector( ":nope" ) );
    CHECK_FALSE( parse_selector( "." ) );
    CHECK_FALSE( parse_selector( "  " ) );
    CHECK( class_id( "panel" ) == class_id( "panel" ) );
    CHECK( class_name( class_id( "panel" ) ) == "panel" );
}

TEST_CASE_FIXTURE( fixture, "規則は詳しさの順(同じなら後が勝つ)に重なり、C++ のスタイルは規則の下の始まりの値(規則が書かない項目はそのまま)" )
{
    sheet.rule( ".card" ).background( color::rgb( 0x111111 ) ).padding( edges::all( 4 ) );
    sheet.rule( ".card.big" ).padding( edges::all( 10 ) );   // 詳しい
    sheet.rule( ".big" ).padding( edges::all( 7 ) ).background( color::rgb( 0x222222 ) );   // 同じ詳しさの .card より後
    visual_style own;
    own.opacity = 0.5f;
    own.background.fill = color::rgb( 0xFF0000 );
    const node a = doc.create( doc.root(), "card", sized( 50, 50 ), own );
    const node b = doc.create( doc.root(), "card big", sized( 50, 50 ) );
    update();

    CHECK( doc.visual( a ).background.fill == color::rgb( 0x111111 ) );   // 規則が書いた項目は規則の値
    CHECK( doc.visual( a ).opacity == 0.5f );                              // 規則が書いていない項目は C++ の値のまま
    CHECK( doc.layout( a ).padding.left == 4.0f );
    CHECK( doc.layout( b ).padding.left == 10.0f );
    CHECK( doc.visual( b ).background.fill == color::rgb( 0x222222 ) );
    CHECK( doc.content_bounds( b ).min.x == doctest::Approx( doc.bounds( b ).min.x + 10.0f ) );

    doc.remove_class( b, "big" );
    update();
    CHECK( doc.layout( b ).padding.left == 4.0f );
    CHECK_FALSE( doc.has_class( b, "big" ) );
    CHECK( doc.has_class( b, "card" ) );
}

TEST_CASE_FIXTURE( fixture, "状態の規則: 色だけが変わるなら並べ直さない。レイアウトに効く項目なら並べ直す" )
{
    sheet.rule( ".button" ).background( color::rgb( 0x303030 ) ).border_width( 1.0f ).border_color( color::transparent() );
    sheet.rule( ".button:hover" ).background( color::rgb( 0x505050 ) ).border_color( color::white() );
    sheet.rule( ".button:selected" ).padding( edges::all( 6 ) );
    const node b = doc.create( doc.root(), "button", sized( 80, 30 ) );
    update();
    CHECK( doc.visual( b ).background.fill == color::rgb( 0x303030 ) );

    doc.set_state( b, state_bit::hover, true );
    update();
    CHECK( doc.visual( b ).background.fill == color::rgb( 0x505050 ) );
    CHECK( doc.visual( b ).background.border == border_style::all( 1.0f, color::white() ) );
    CHECK( doc.statistics().laid_out == 0 );

    doc.set_state( b, state_bit::selected, true );
    update();
    CHECK( doc.layout( b ).padding.top == 6.0f );
    CHECK( doc.statistics().laid_out > 0 );

    doc.set_state( b, state_bit::hover | state_bit::selected, false );
    update();
    CHECK( doc.state( b ) == 0 );
    CHECK( doc.visual( b ).background.fill == color::rgb( 0x303030 ) );
    CHECK( doc.layout( b ).padding.top == 0.0f );

    // 直接指定の色を変えても並べ直さない
    doc.edit_visual( b ).opacity = 0.5f;
    update();
    CHECK( doc.statistics().laid_out == 0 );
    CHECK( doc.visual( b ).opacity == 0.5f );
}

TEST_CASE_FIXTURE( fixture, "先祖の条件と文字の色の受け継ぎ: 乗ったボタンの中の文字の色が変わる" )
{
    sheet.rule( ".button" ).text_color( color::rgb( 0xAAAAAA ) );
    sheet.rule( ".button:hover" ).text_color( color::white() );
    sheet.rule( ".panel:hover .icon" ).opacity( 0.25f );
    const node panel = doc.create( doc.root(), "panel", sized( 200, 100 ) );
    const node button = doc.create( panel, "button", sized( 100, 40 ) );
    const node icon = doc.create( button, "icon", sized( 10, 10 ) );
    const node label = doc.create_text( button, "OK", { .style = { .fill = color::rgb( 0xFF0000 ) } } );
    update();
    CHECK( doc.visual( icon ).opacity == 1.0f );

    doc.set_state( panel, state_bit::hover, true );
    update();
    CHECK( doc.visual( icon ).opacity == 0.25f );   // 先祖の状態が変わると子孫も計算し直す

    interaction ui_input( doc );
    platform::input_state input;
    input.cursor = doc.bounds( icon ).min + glm::vec2( 1.0f );
    input.cursor_inside = true;
    ui_input.process( input, {}, 0.016f );   // interaction が hover を付ける(panel、button、icon とルート)
    update();
    CHECK( ( doc.state( button ) & state_bit::hover ) != 0 );
    CHECK( ( doc.state( icon ) & state_bit::hover ) != 0 );

    // 文字の要素に色の規則が無くても、一番近い先祖の text_color で描く(要素の中身の色より勝つ)
    draw_list list;
    doc.paint( list );
    (void)label;   // フォントが無いので字の図形は出ない。受け継ぎは visual で確認する
    CHECK( doc.visual( button ).text_color == color::white() );

    input.cursor = glm::vec2( 900.0f );
    ui_input.process( input, {}, 0.016f );
    update();
    CHECK( doc.state( button ) == 0 );
    CHECK( doc.visual( button ).text_color == color::rgb( 0xAAAAAA ) );
    CHECK( doc.visual( icon ).opacity == 1.0f );
}

TEST_CASE_FIXTURE( fixture, "interaction は pressed・focus・focus_visible も付ける" )
{
    visual_style focusable;
    focusable.focusable = true;
    const node a = doc.create( doc.root(), "item", sized( 50, 50 ), focusable );
    update();
    interaction input( doc );

    platform::input_state down;
    down.cursor = glm::vec2( 10.0f );
    down.cursor_inside = true;
    down.pointer_events = { { platform::mouse_button::left, true, down.cursor } };
    down.buttons_down.set( 0 );
    input.process( down, {}, 0.016f );
    CHECK( ( doc.state( a ) & state_bit::pressed ) != 0 );
    CHECK( ( doc.state( a ) & state_bit::focus ) != 0 );
    CHECK( ( doc.state( a ) & state_bit::focus_visible ) == 0 );   // ポインタで移した

    platform::input_state up;
    up.cursor = down.cursor;
    up.cursor_inside = true;
    up.pointer_events = { { platform::mouse_button::left, false, down.cursor } };
    input.process( up, {}, 0.016f );
    CHECK( ( doc.state( a ) & state_bit::pressed ) == 0 );

    input.set_focus( a, input_source::keyboard );
    input.process( {}, {}, 0.016f );
    CHECK( ( doc.state( a ) & state_bit::focus_visible ) != 0 );
    input.set_focus( {} );
    input.process( {}, {}, 0.016f );
    CHECK( ( doc.state( a ) & ( state_bit::focus | state_bit::focus_visible ) ) == 0 );
}

TEST_CASE_FIXTURE( fixture, "スタイルシートを変えるとすべての要素を計算し直す。外すと直接指定のスタイルに戻る" )
{
    const node a = doc.create( doc.root(), "card", sized( 50, 50 ) );
    update();
    CHECK( doc.visual( a ).background.fill == color::transparent() );

    style_patch& card = sheet.rule( ".card" ).background( color::rgb( 0x123456 ) );
    update();
    CHECK( doc.visual( a ).background.fill == color::rgb( 0x123456 ) );

    card.background( color::rgb( 0x654321 ) );   // 返した差分を後から書き換えたら touch()
    sheet.touch();
    update();
    CHECK( doc.visual( a ).background.fill == color::rgb( 0x654321 ) );

    sheet.rule( "not a selector" );   // 読めない規則はどの要素にも合わない
    update();
    CHECK( doc.visual( a ).background.fill == color::rgb( 0x654321 ) );

    doc.set_style_sheet( nullptr );
    update();
    CHECK( doc.visual( a ).background.fill == color::transparent() );
}

TEST_CASE_FIXTURE( fixture, "文字の項目: 大きさを変えると並べ直す" )
{
    sheet.rule( ".title" ).font_size( 32.0f ).text_align( text_align::center );
    const node t = doc.create_text( doc.root(), "abc", { .size = 12.0f } );
    update();
    doc.add_class( t, "title" );
    update();
    CHECK( doc.statistics().laid_out > 0 );
    // 文字の大きさは text_layout に出る(フォントが無いので行は無い)。中身のスタイルはそのまま残る
    doc.remove_class( t, "title" );
    update();
    CHECK( doc.statistics().laid_out > 0 );
}

TEST_CASE( "曲線: 端は 0 と 1、直線はそのまま、ease は先に速く進む" )
{
    CHECK( easing::linear()( 0.3f ) == doctest::Approx( 0.3f ) );
    CHECK( easing::ease()( 0.0f ) == doctest::Approx( 0.0f ) );
    CHECK( easing::ease()( 1.0f ) == doctest::Approx( 1.0f ) );
    CHECK( easing::ease()( 0.5f ) == doctest::Approx( 0.8024f ).epsilon( 0.01 ) );   // CSS の ease の中間
    CHECK( easing::ease_in()( 0.25f ) < 0.25f );
    CHECK( easing::ease_out()( 0.25f ) > 0.25f );
    CHECK( easing::ease_in_out()( 0.5f ) == doctest::Approx( 0.5f ).epsilon( 0.01 ) );
}

namespace
{
    struct transition_fixture : fixture
    {
        node button;

        transition_fixture()
        {
            sheet.rule( ".button" ).background( color::rgb( 0x000000 ) ).opacity( 1.0f ).transition( style_property::background, 1.0f, easing::linear() );
            sheet.rule( ".button:hover" ).background( color::rgb( 0xC8C8C8 ) ).opacity( 0.5f );   // opacity は動かさない
            button = doc.create( doc.root(), "button", sized( 50, 50 ) );
            step( 0.0f );
        }

        void step( float dt ) { doc.update( glm::vec2( 1000.0f ), 1.0f, dt ); }
        u8 red() const { return doc.visual( button ).background.fill.r; }
    };
}

TEST_CASE_FIXTURE( transition_fixture, "トランジション: 書いた項目だけ時間をかけて変わり、途中で戻ると今の値から戻る" )
{
    CHECK( red() == 0 );   // 初めてのスタイルでは動かさない
    CHECK_FALSE( doc.animating() );

    doc.set_state( button, state_bit::hover, true );
    step( 0.0f );
    CHECK( red() == 0 );
    CHECK( doc.visual( button ).opacity == 0.5f );   // トランジションの無い項目はすぐ
    CHECK( doc.animating() );

    step( 0.25f );
    CHECK( red() == doctest::Approx( 50 ).epsilon( 0.03 ) );
    CHECK( doc.statistics().laid_out == 0 );   // 色だけなので並べ直さない

    doc.set_state( button, state_bit::hover, false );   // 途中(50)で戻る
    step( 0.0f );
    CHECK( red() == doctest::Approx( 50 ).epsilon( 0.03 ) );
    step( 0.5f );
    CHECK( red() == doctest::Approx( 25 ).epsilon( 0.06 ) );
    step( 0.6f );
    CHECK( red() == 0 );
    CHECK_FALSE( doc.animating() );
}

TEST_CASE_FIXTURE( fixture, "トランジション: すべての項目、遅れ、透明から色へ(黒ずまない)、枠線の太さは並べ直す" )
{
    sheet.rule( ".box" ).background( color::transparent() ).border_width( 0.0f ).transition_all( 1.0f, easing::linear(), 0.5f );
    sheet.rule( ".box:selected" ).background( color::rgba( 0xFF000080 ) ).border_width( 4.0f );
    const node box = doc.create( doc.root(), "box", sized( 50, 50 ) );
    doc.update( glm::vec2( 1000.0f ), 1.0f, 0.0f );

    doc.set_state( box, state_bit::selected, true );
    doc.update( glm::vec2( 1000.0f ), 1.0f, 0.0f );   // ここから動き始める(変えた後の update() の時刻)
    doc.update( glm::vec2( 1000.0f ), 1.0f, 0.4f );   // 遅れの中
    CHECK( doc.visual( box ).background.fill.a == 0 );
    doc.update( glm::vec2( 1000.0f ), 1.0f, 0.6f );   // 遅れの後 0.5 秒 = 半分
    const color half = doc.visual( box ).background.fill;
    CHECK( half.r == 255 );   // 不透明度を掛けて混ぜるので、色は赤のまま薄くなる
    CHECK( half.a == doctest::Approx( 64 ).epsilon( 0.05 ) );
    CHECK( doc.visual( box ).background.border.top.width == doctest::Approx( 2.0f ) );
    CHECK( doc.visual( box ).background.border.left.width == doctest::Approx( 2.0f ) );
    CHECK( doc.statistics().laid_out > 0 );   // 枠線の太さが動いている間は並べ直す
    doc.update( glm::vec2( 1000.0f ), 1.0f, 1.0f );
    CHECK( doc.visual( box ).background.border == border_style::all( 4.0f, color::transparent() ) );
    CHECK_FALSE( doc.animating() );
}

TEST_CASE_FIXTURE( fixture, "トランジション: 一番詳しい規則のものを使う。no_transition ならすぐに変わる" )
{
    sheet.rule( ".item" ).background( color::rgb( 0x000000 ) ).transition_all( 1.0f, easing::linear() );
    sheet.rule( ".item:pressed" ).background( color::rgb( 0xFFFFFF ) ).no_transition();
    const node item = doc.create( doc.root(), "item", sized( 50, 50 ) );
    doc.update( glm::vec2( 1000.0f ), 1.0f, 0.0f );
    doc.set_state( item, state_bit::pressed, true );
    doc.update( glm::vec2( 1000.0f ), 1.0f, 0.0f );
    CHECK( doc.visual( item ).background.fill.r == 255 );   // 押したらすぐ
    doc.set_state( item, state_bit::pressed, false );
    doc.update( glm::vec2( 1000.0f ), 1.0f, 0.5f );         // 離したら .item のトランジションで戻る
    CHECK( doc.visual( item ).background.fill.r == doctest::Approx( 255 ).epsilon( 0.01 ) );
    doc.update( glm::vec2( 1000.0f ), 1.0f, 0.5f );
    CHECK( doc.visual( item ).background.fill.r == doctest::Approx( 128 ).epsilon( 0.03 ) );
}

TEST_CASE_FIXTURE( fixture, "トランジション: skip_transitions の後のスタイルはすぐに変わり、動いている途中のものも止める" )
{
    sheet.rule( ".item" ).background( color::rgb( 0x000000 ) ).transition_all( 1.0f, easing::linear() );
    sheet.rule( ".item:selected" ).background( color::rgb( 0xFFFFFF ) );
    const node item = doc.create( doc.root(), "item", sized( 50, 50 ) );
    doc.update( glm::vec2( 1000.0f ), 1.0f, 0.0f );
    doc.set_state( item, state_bit::selected, true );
    doc.update( glm::vec2( 1000.0f ), 1.0f, 0.0f );
    doc.update( glm::vec2( 1000.0f ), 1.0f, 0.5f );
    CHECK( doc.animating() );   // 白へ動いている途中
    doc.set_state( item, state_bit::selected, false );
    doc.skip_transitions( item );   // 別の物として使い回す
    doc.update( glm::vec2( 1000.0f ), 1.0f, 0.0f );
    CHECK( doc.visual( item ).background.fill.r == 0 );
    CHECK_FALSE( doc.animating() );
    doc.set_state( item, state_bit::selected, true );   // その後はまたトランジションする
    doc.update( glm::vec2( 1000.0f ), 1.0f, 0.0f );
    doc.update( glm::vec2( 1000.0f ), 1.0f, 0.5f );
    CHECK( doc.visual( item ).background.fill.r == doctest::Approx( 128 ).epsilon( 0.03 ) );
}

// --- 文字列・ファイル(.nss) ---

#include "support/read_file.h"

#include <filesystem>

TEST_CASE_FIXTURE( fixture, "スタイルシートの文字列: 項目・値・変数・セレクターの並び・コメント" )
{
    const style_parse_result r = parse_style_sheet( R"(
        /* 色 */
        $accent: #7f5af0;
        $fade: 0.2s ease-out;
        .a, .b:hover {   // 2 つの規則になる
            background: $accent;
            padding: 1px 2px 3px 4px;
            margin: 5px 6px;
            border: 1.5px rgba( 255, 0, 0, 0.5 );
            border-radius: 1px 2px;
            width: 50%;
            height: auto;
            gap: 4px 8px;
            flex-direction: column;
            justify-content: space-between;
            align-items: center;
            opacity: 0.5;
            color: #fff8;
            cursor: pointer;
            box-shadow: 0 2px 8px #00000080;
            font-size: 18px;
            white-space: nowrap;
            transition: background $fade, opacity 150ms linear 50ms;
        }
        .g { background: linear-gradient( 90deg, #000, white ); pointer-events: none; display: none; }
    )",
                                                    sheet, "test.nss" );
    CHECK( r.errors == 0 );
    CHECK( r.rules == 3 );

    const node a = doc.create( doc.root(), "a" );
    const node t = doc.create_text( a, "x" );
    doc.add_class( t, "a" );
    const node g = doc.create( doc.root(), "g" );
    update();
    const layout_style& l = doc.layout( a );
    const visual_style& v = doc.visual( a );
    CHECK( v.background.fill == color::rgb( 0x7F5AF0 ) );
    CHECK( l.padding == edges{ 4, 1, 2, 3 } );   // CSS の順(上 右 下 左)
    CHECK( l.margin == edges{ 6, 5, 6, 5 } );
    CHECK( v.background.border == border_style::all( 1.5f, color{ 255, 0, 0, 128 } ) );
    CHECK( v.background.radius.top_left == 1.0f );
    CHECK( v.background.radius.top_right == 2.0f );
    CHECK( v.background.radius.bottom_right == 1.0f );
    CHECK( l.width == length::percent( 50 ) );
    CHECK( l.height.is_auto() );
    CHECK( l.gap == glm::vec2( 8, 4 ) );   // 行 列 → x は列の間
    CHECK( l.direction == flex_direction::column );
    CHECK( l.justify_content == justify::space_between );
    CHECK( l.align_items == align::center );
    CHECK( v.opacity == 0.5f );
    CHECK( v.text_color == color::rgba( 0xFFFFFF88 ) );
    CHECK( v.cursor == platform::cursor_shape::hand );
    REQUIRE( v.shadows.size() == 1 );
    CHECK( v.shadows[ 0 ].offset == glm::vec2( 0, 2 ) );
    CHECK( v.shadows[ 0 ].blur == 8.0f );
    CHECK( v.shadows[ 0 ].shadow == color::rgba( 0x00000080 ) );
    REQUIRE( doc.visual( g ).background.gradient );
    CHECK( doc.visual( g ).background.gradient->angle == 90.0f );
    CHECK_FALSE( doc.visual( g ).hit_testable );
    CHECK( doc.layout( g ).display == display::none );

    const auto& rule = sheet.at( 0 );
    REQUIRE( rule.patch.transitions().size() == 2 );
    CHECK( rule.patch.transitions()[ 0 ].property == style_property::background );
    CHECK( rule.patch.transitions()[ 0 ].duration == doctest::Approx( 0.2f ) );
    CHECK( rule.patch.transitions()[ 0 ].curve == easing::ease_out() );
    CHECK( rule.patch.transitions()[ 1 ].duration == doctest::Approx( 0.15f ) );
    CHECK( rule.patch.transitions()[ 1 ].delay == doctest::Approx( 0.05f ) );
}

TEST_CASE( "セレクター: > は直接の親。空白と混ぜられ、間違った書き方は読まない" )
{
    const auto s = parse_selector( ".list > .row .label" );
    REQUIRE( s );
    REQUIRE( s->parts.size() == 3 );
    CHECK( s->parts[ 0 ].direct );
    CHECK_FALSE( s->parts[ 1 ].direct );
    CHECK( s->specificity == 3 );
    CHECK( parse_selector( ".a>.b" )->parts[ 0 ].direct );   // 空白なしでも
    CHECK( parse_selector( ".a:hover>.b" )->parts[ 0 ].states == state_bit::hover );
    CHECK_FALSE( parse_selector( "> .a" ) );
    CHECK_FALSE( parse_selector( ".a >" ) );
    CHECK_FALSE( parse_selector( ".a > > .b" ) );
}

TEST_CASE_FIXTURE( fixture, "> の規則は直接の子だけに合う。空白と混ぜても、合う先祖を探し直す" )
{
    sheet.rule( ".list > .row" ).opacity( 0.5f );
    sheet.rule( ".a > .b .c" ).opacity( 0.25f );
    const node list = doc.create( doc.root(), "list" );
    const node row = doc.create( list, "row" );
    const node nested = doc.create( row, "row" );   // 孫(親は .row)

    // .a > .b .c: 近い .b(親が .a でない)ではなく、遠い .b(親が .a)で合う
    const node a = doc.create( doc.root(), "a" );
    const node far_b = doc.create( a, "b" );
    const node near_b = doc.create( far_b, "b" );
    const node c = doc.create( near_b, "c" );
    const node lone = doc.create( doc.root(), "b" );
    const node lone_c = doc.create( lone, "c" );
    update();
    CHECK( doc.visual( row ).opacity == 0.5f );
    CHECK( doc.visual( nested ).opacity == 1.0f );
    CHECK( doc.visual( c ).opacity == 0.25f );
    CHECK( doc.visual( lone_c ).opacity == 1.0f );

    // 親を替えると合わなくなる
    doc.move( row, doc.root() );
    update();
    CHECK( doc.visual( row ).opacity == 1.0f );
}

TEST_CASE( "規則が依る状態・クラス: 対象・すぐ左の >・それより左の先祖に分ける" )
{
    style_sheet sheet;
    parse_style_sheet( ".a:hover { opacity: 0.5; } .a:pressed > .b { opacity: 0.5; } .a:selected > .b > .c { opacity: 0.5; } "
                       ".x:focus .b:checked > .c { opacity: 0.5; } .d .e { opacity: 0.5; }",
                       sheet );
    const style_dependencies& d = sheet.dependencies();
    CHECK( d.target_states == state_bit::hover );
    CHECK( d.parent_states == ( state_bit::pressed | state_bit::checked ) );
    CHECK( d.ancestor_states == ( state_bit::selected | state_bit::focus ) );
    CHECK( d.ancestor_conditions );
    CHECK( d.has_ancestor_class( class_id( "a" ) ) );
    CHECK( d.has_ancestor_class( class_id( "d" ) ) );
    CHECK_FALSE( d.has_ancestor_class( class_id( "e" ) ) );   // 対象の条件だけのクラス
    CHECK_FALSE( d.has_ancestor_class( class_id( "c" ) ) );
    sheet.clear();
    CHECK( sheet.dependencies().target_states == 0 );
    CHECK_FALSE( sheet.dependencies().ancestor_conditions );
}

TEST_CASE_FIXTURE( fixture, "状態・クラスの変化: 依る規則の範囲(自分・子・子孫)だけスタイルを計算し直し、古いスタイルは残らない" )
{
    parse_style_sheet( R"(
.row:hover { background: #111111; }
.row:pressed > .cell { opacity: 0.5; }
.mark:pressed { border-radius: 5px; }
.row:selected .mark { opacity: 0.25; }
.row:focus > .cell > .mark { color: #00ff00; }
.list:invalid .cell .mark { color: #ff0000; }
.list.dense > .row .mark { border-radius: 3px; }
.cell.wide { background: #222222; }
.wide > .mark:checked { opacity: 0.75; }
)",
                       sheet );
    const node list = doc.create( doc.root(), "list" );
    std::vector<node> nodes{ list };
    std::vector<node> rows;
    for( int r = 0; r < 3; ++r )
    {
        const node row = doc.create( list, "row" );
        rows.push_back( row );
        nodes.push_back( row );
        for( int c = 0; c < 2; ++c )
        {
            const node cell = doc.create( row, "cell" );
            nodes.push_back( cell );
            nodes.push_back( doc.create( cell, "mark" ) );
        }
    }
    update();

    // 範囲: 規則の無い状態は計算し直さない、対象だけなら自分、すぐ左の > なら子まで、先祖の条件なら子孫すべて
    const auto restyled_after = [ & ]( auto change ) {
        change();
        update();
        return doc.statistics().restyled;
    };
    CHECK( restyled_after( [ & ] { doc.set_state( rows[ 0 ], state_bit::disabled, true ); } ) == 0 );
    CHECK( restyled_after( [ & ] { doc.set_state( rows[ 0 ], state_bit::hover, true ); } ) == 1 );
    CHECK( restyled_after( [ & ] { doc.set_state( rows[ 0 ], state_bit::pressed, true ); } ) == 3 );    // 行と 2 つのセル
    CHECK( restyled_after( [ & ] { doc.set_state( rows[ 0 ], state_bit::selected, true ); } ) == 5 );   // 行と子孫
    CHECK( restyled_after( [ & ] { doc.add_class( rows[ 1 ], "other" ); } ) == 1 );
    CHECK( restyled_after( [ & ] { doc.add_class( list, "dense" ); } ) == 16 );   // 先祖の条件のクラス
    CHECK( restyled_after( [ & ] { doc.set_classes( list, "list dense" ); } ) == 0 );   // 同じ
    CHECK( restyled_after( [ & ] { doc.set_classes( list, "list" ); } ) == 16 );

    // 状態とクラスをでたらめに変えても、すべてを計算し直したときと同じスタイルになる
    const auto snapshot = [ & ] {
        std::vector<visual_style> out;
        for( const node n : nodes )
        {
            out.push_back( doc.visual( n ) );
        }
        return out;
    };
    const auto same = []( const visual_style& a, const visual_style& b ) {
        return a.opacity == b.opacity && a.text_color == b.text_color && a.background.fill == b.background.fill &&
               a.background.radius == b.background.radius;
    };
    const state_flags states[] = { state_bit::hover, state_bit::pressed, state_bit::selected, state_bit::focus, state_bit::checked, state_bit::invalid };
    const char* const classes[] = { "dense", "wide", "other" };
    u32 seed = 12345;
    const auto next = [ & ]( u32 n ) {
        seed = seed * 1664525u + 1013904223u;
        return ( seed >> 8 ) % n;
    };
    for( int step = 0; step < 300; ++step )
    {
        const node target = nodes[ next( static_cast<u32>( nodes.size() ) ) ];
        if( next( 3 ) == 0 )
        {
            doc.toggle_class( target, classes[ next( 3 ) ], next( 2 ) == 0 );
        }
        else
        {
            doc.set_state( target, states[ next( 6 ) ], next( 2 ) == 0 );
        }
        update();
        const std::vector<visual_style> incremental = snapshot();
        sheet.touch();   // すべての要素を計算し直す
        update();
        const std::vector<visual_style> full = snapshot();
        for( std::size_t i = 0; i < nodes.size(); ++i )
        {
            CHECK_MESSAGE( same( incremental[ i ], full[ i ] ), "step ", step, " node ", i );
        }
    }
}

TEST_CASE_FIXTURE( fixture, "スタイルシートの文字列: 片側だけの padding / margin、margin: auto、left / right / top / bottom" )
{
    const style_parse_result r = parse_style_sheet( R"(
        .a { padding: 4px; padding-left: 10px; margin: 2px auto; margin-top: auto; margin-bottom: 7px; }
        .b { margin-left: 3px; right: 24px; top: 8px; }
        .c { padding-top: 1px; padding: 6px; }   // 後に書いた padding が勝つ
    )",
                                                    sheet, "sides.nss" );
    CHECK( r.errors == 0 );
    const node a = doc.create( doc.root(), "a" );
    const node b = doc.create( doc.root(), "b" );
    const node c = doc.create( doc.root(), "c" );
    update();
    CHECK( doc.layout( a ).padding == edges{ 10, 4, 4, 4 } );
    CHECK( doc.layout( a ).margin == edges{ 0, 0, 0, 7 } );
    CHECK( doc.layout( a ).margin_auto == edge_flags{ true, true, true, false } );
    CHECK( doc.layout( b ).margin.left == 3.0f );
    CHECK( doc.layout( b ).inset.right == 24.0f );
    CHECK( doc.layout( b ).inset_specified.right );
    CHECK( doc.layout( b ).inset.top == 8.0f );
    CHECK( doc.layout( b ).inset_specified.top );
    CHECK_FALSE( doc.layout( b ).inset_specified.bottom );
    CHECK( doc.layout( c ).padding == edges::all( 6 ) );

    // 詳しい規則の片側が、詳しくない規則の4辺の上に重なる
    sheet.clear();
    sheet.rule( ".a" ).padding( edges::all( 5 ) );
    sheet.rule( ".a.x" ).padding_right( 9 );
    doc.add_class( a, "x" );
    update();
    CHECK( doc.layout( a ).padding == edges{ 5, 5, 9, 5 } );
}

TEST_CASE_FIXTURE( fixture, "スタイルシートの書き間違い: ファイル名と行を出し、その宣言・規則だけを飛ばす" )
{
    const style_parse_result r = parse_style_sheet( ".a {\n  background: #12;\n  nope: 1;\n  opacity: 0.25;\n}\n.b + .c { opacity: 1; }\n.d { color: $missing; }\n.e { opacity: 0.5 ",
                                                    sheet, "bad.nss" );
    CHECK( r.errors == 5 );
    REQUIRE( r.messages.size() == 5 );
    CHECK( r.messages[ 0 ].starts_with( "bad.nss:2:" ) );   // 値
    CHECK( r.messages[ 1 ].starts_with( "bad.nss:3:" ) );   // 知らない項目
    CHECK( r.messages[ 2 ].starts_with( "bad.nss:6:" ) );   // セレクター
    CHECK( r.messages[ 3 ].starts_with( "bad.nss:7:" ) );   // 変数
    CHECK( r.messages[ 4 ].starts_with( "bad.nss:8:" ) );   // 閉じていない
    CHECK( r.rules == 3 );   // .a、.d(宣言は飛ばす)、.e(閉じていないが読めたところまで)
    const node a = doc.create( doc.root(), "a" );
    update();
    CHECK( doc.visual( a ).opacity == 0.25f );   // 正しい宣言は使う
}

TEST_CASE( "サンプルのスタイルシート(ui/inventory.nss)に間違いが無い" )
{
    ui::style_sheet sheet;
    const style_parse_result r = parse_style_sheet( test::read_text( std::filesystem::path( NE_TEST_ASSETS ) / "ui/inventory.nss" ), sheet, "inventory.nss" );
    CHECK( r.errors == 0 );
    CHECK( r.rules > 20 );
}

TEST_CASE_FIXTURE( fixture, "スタイルシートを空にして読み直すと、作った要素はそのままで見た目だけが変わる" )
{
    parse_style_sheet( ".card { background: #ff0000; }", sheet, "test.nss" );
    const node card = doc.create( doc.root(), "card", sized( 10, 10 ) );
    update();
    CHECK( doc.visual( card ).background.fill == color::rgb( 0xFF0000 ) );

    sheet.clear();
    parse_style_sheet( ".card { background: #00ff00; }", sheet, "test.nss" );
    update();
    CHECK( doc.alive( card ) );
    CHECK( doc.visual( card ).background.fill == color::rgb( 0x00FF00 ) );
}

TEST_CASE_FIXTURE( fixture, "スタイルシート: text-outline / text-glow。付けると距離の表を作るよう並べ直し、none で消す" )
{
    const style_parse_result r = parse_style_sheet( R"(
        .title { text-outline: 2px #000000; text-glow: 6px #7f5af0cc; }
        .title.plain { text-outline: none; text-glow: none; }
        .bad { text-outline: 2px; }
    )",
                                                    sheet, "effects.nss" );
    CHECK( r.errors == 1 );
    const node t = doc.create_text( doc.root(), "abc" );
    update();
    const u32 laid = doc.statistics().text_layouts;
    doc.add_class( t, "title" );
    update();
    CHECK( doc.text_settings( t )->style.outline_width == 2.0f );
    CHECK( doc.text_settings( t )->style.outline == color::rgb( 0x000000 ) );
    CHECK( doc.text_settings( t )->style.glow_radius == 6.0f );
    CHECK( doc.text_settings( t )->style.glow == color::rgba( 0x7F5AF0CC ) );
    CHECK( doc.statistics().laid_out > 0 );   // 距離の表を作るので並べ直す(色だけなら並べ直さない)
    (void)laid;
    doc.add_class( t, "plain" );
    update();
    CHECK_FALSE( doc.text_settings( t )->style.has_effects() );
}

TEST_CASE_FIXTURE( fixture, "スタイルシート: font-weight は数・normal・bold。変えたら並べ直す" )
{
    const style_parse_result r = parse_style_sheet( R"(
        .a { font-weight: bold; }
        .a.b { font-weight: 600; }
        .a.c { font-weight: normal; }
        .bad1 { font-weight: heavy; }
        .bad2 { font-weight: 0; }
    )",
                                                    sheet, "weight.nss" );
    CHECK( r.errors == 2 );
    const node t = doc.create_text( doc.root(), "abc" );
    update();
    CHECK( doc.text_settings( t )->weight == 0.0f );
    doc.add_class( t, "a" );
    update();
    CHECK( doc.text_settings( t )->weight == 700.0f );
    CHECK( doc.statistics().laid_out > 0 );
    doc.add_class( t, "b" );
    update();
    CHECK( doc.text_settings( t )->weight == 600.0f );
    doc.remove_class( t, "b" );
    doc.add_class( t, "c" );
    update();
    CHECK( doc.text_settings( t )->weight == 400.0f );
}

TEST_CASE( "スタイルシートを重ねる: レイヤー(ウィジェットが先)→ 詳しさ → シートの順 → 規則の順。外す・入れ替える・バージョン" )
{
    text_system text;
    document doc{ text };
    style_sheet component;
    parse_style_sheet( R"(
        .item { background: #111111; color: #aaaaaa; }
        .item:selected { background: #222222; }
        .panel .item { border-radius: 3px; }
    )",
                       component, "component.nss" );
    style_sheet app_sheet;
    parse_style_sheet( ".item { background: #333333; } .label { color: #ff0000; }", app_sheet, "app.nss" );
    style_sheet later;
    parse_style_sheet( ".item { background: #444444; }", later, "later.nss" );

    const node item = doc.create( doc.root(), "item", sized( 10.0f, 10.0f ) );
    const node label = doc.create_rich_text( doc.root(), "a<span class=label>b</span>" );
    // 先にアプリのレイヤーを足しても、ウィジェットのレイヤーの後に重なる
    doc.add_style_sheet( app_sheet );
    doc.add_style_sheet( component, style_layer::component );
    doc.add_style_sheet( app_sheet );   // 2 回目は何もしない
    CHECK( doc.style_sheet_count() == 2 );
    doc.update( glm::vec2( 100.0f ), 1.0f );
    CHECK( doc.visual( item ).background.fill == color::rgb( 0x333333 ) );   // 同じ詳しさならアプリ
    CHECK( doc.visual( item ).text_color == color::rgb( 0xAAAAAA ) );        // アプリが書かない項目はウィジェットのまま

    doc.set_state( item, state_bit::selected, true );
    doc.update( glm::vec2( 100.0f ), 1.0f );
    CHECK( doc.visual( item ).background.fill == color::rgb( 0x333333 ) );   // レイヤーは詳しさより先: 詳しいウィジェットの規則よりアプリが勝つ(CSS と同じ)
    doc.set_state( item, state_bit::selected, false );

    // 同じレイヤーならシートの順
    doc.add_style_sheet( later );
    doc.update( glm::vec2( 100.0f ), 1.0f );
    CHECK( doc.visual( item ).background.fill == color::rgb( 0x444444 ) );
    doc.remove_style_sheet( later );
    doc.update( glm::vec2( 100.0f ), 1.0f );
    CHECK( doc.visual( item ).background.fill == color::rgb( 0x333333 ) );

    // 後のシートのバージョンが上がったら計算し直す
    app_sheet.rule( ".item" ).background( color::rgb( 0x555555 ) );
    app_sheet.touch();
    doc.update( glm::vec2( 100.0f ), 1.0f );
    CHECK( doc.visual( item ).background.fill == color::rgb( 0x555555 ) );

    // set_style_sheet はアプリのレイヤーだけを入れ替える(ウィジェットのレイヤーは残る)
    doc.set_style_sheet( nullptr );
    doc.update( glm::vec2( 100.0f ), 1.0f );
    CHECK( doc.style_sheet_count() == 1 );
    CHECK( doc.visual( item ).background.fill == color::rgb( 0x111111 ) );

    // 先祖の条件がウィジェットのシートにだけあっても、親を替えると合わせ直す
    const node panel = doc.create( doc.root(), "panel" );
    doc.move( item, panel );
    doc.update( glm::vec2( 100.0f ), 1.0f );
    CHECK( doc.visual( item ).background.radius.top_left == 3.0f );

    // リッチテキストの範囲にもアプリのシートが効く
    doc.set_style_sheet( &app_sheet );
    doc.update( glm::vec2( 100.0f ), 1.0f );
    (void)label;
}

TEST_CASE( "スタイルシートを重ねる: キーフレームは後のレイヤー・後のシートの同じ名前が勝つ" )
{
    text_system text;
    document doc{ text };
    style_sheet component;
    parse_style_sheet( "@keyframes glow { from { opacity: 0.2; } to { opacity: 0.2; } } .a { animation: glow 1s infinite; }", component, "c.nss" );
    style_sheet app_sheet;
    parse_style_sheet( "@keyframes glow { from { opacity: 0.7; } to { opacity: 0.7; } }", app_sheet, "a.nss" );
    doc.add_style_sheet( component, style_layer::component );
    const node a = doc.create( doc.root(), "a", sized( 10.0f, 10.0f ) );
    doc.update( glm::vec2( 100.0f ), 1.0f, 0.0f );
    doc.update( glm::vec2( 100.0f ), 1.0f, 0.1f );
    draw_list list;
    CHECK( doc.animating() );
    doc.add_style_sheet( app_sheet );
    doc.update( glm::vec2( 100.0f ), 1.0f, 0.1f );
    // 見えている不透明度(アニメーションを重ねた値)は描いた図形の色で確認する
    list.clear();
    doc.edit_visual( a ).background.fill = color::rgb( 0xFFFFFF );
    doc.update( glm::vec2( 100.0f ), 1.0f, 0.1f );
    doc.paint( list );
    REQUIRE( !list.primitives().empty() );
    const float alpha = static_cast<float>( list.primitives().back().color >> 24 );
    CHECK( alpha == doctest::Approx( 0.7f * 255.0f ).epsilon( 0.02 ) );
}

TEST_CASE( "枠線: border-top などの辺ごと、border-width と border-color の 1〜4 個(CSS の順と省き方)、none、書き間違い" )
{
    const color red = color::rgb( 0xFF0000 );
    const color blue = color::rgb( 0x0000FF );
    const color green = color::rgb( 0x00FF00 );
    const auto apply = []( std::string_view text ) {
        style_patch patch;
        const std::vector<std::string> errors = parse_style_declarations( text, patch );
        visual_style out;
        layout_style unused;
        patch.apply( unused, out, nullptr );
        return std::make_pair( !errors.empty(), out.background.border );
    };
    auto [ e0, b0 ] = apply( "border-top: 2px #f00; border-left-width: 3px; border-left-color: #00f" );
    CHECK_FALSE( e0 );
    CHECK( b0.top == border_side{ 2.0f, red } );
    CHECK( b0.left == border_side{ 3.0f, blue } );
    CHECK( b0.right == border_side{} );
    CHECK_FALSE( b0.uniform() );

    auto [ e1, b1 ] = apply( "border-width: 1px 2px 3px 4px" );   // 上 右 下 左
    CHECK_FALSE( e1 );
    CHECK( b1.top.width == 1.0f );
    CHECK( b1.right.width == 2.0f );
    CHECK( b1.bottom.width == 3.0f );
    CHECK( b1.left.width == 4.0f );
    auto [ e2, b2 ] = apply( "border-width: 1px 2px" );
    CHECK_FALSE( e2 );
    CHECK( b2.bottom.width == 1.0f );
    CHECK( b2.left.width == 2.0f );
    auto [ e3, b3 ] = apply( "border-color: #f00 #00f #0f0" );   // 左は右と同じ
    CHECK_FALSE( e3 );
    CHECK( b3.top.fill == red );
    CHECK( b3.right.fill == blue );
    CHECK( b3.bottom.fill == green );
    CHECK( b3.left.fill == blue );
    auto [ e4, b4 ] = apply( "border: 2px #f00; border-bottom: none" );
    CHECK_FALSE( e4 );
    CHECK( b4.top == border_side{ 2.0f, red } );
    CHECK( b4.bottom.width == 0.0f );
    CHECK( b4.bottom.fill == red );   // none は太さだけ 0(色は残る)
    CHECK( apply( "border-top: 2px" ).first );
    CHECK( apply( "border-top-width: -1px" ).first );
    CHECK( apply( "border-color: #f00 #f00 #f00 #f00 #f00" ).first );
    CHECK( apply( "border-right: 1px #00f" ).second.right == border_side{ 1.0f, blue } );
    CHECK( apply( "border-bottom-color: #0f0" ).second.bottom.fill == green );

    // C++ の書き方: border_width / border_color / border は 4 辺
    style_patch q;
    q.border( 1.5f, red ).border_left_width( 4.0f );
    visual_style w;
    layout_style l;
    q.apply( l, w, nullptr );
    CHECK( w.background.border.top == border_side{ 1.5f, red } );
    CHECK( w.background.border.left == border_side{ 4.0f, red } );
}

TEST_CASE( "枠線: transition の border-color・border-width は 4 辺、border-top-color は 1 辺" )
{
    style_sheet sheet;
    const style_parse_result parsed = parse_style_sheet( ".a { transition: border-color 0.2s, border-top-width 0.1s; }", sheet, "t.nss" );
    REQUIRE( parsed.errors == 0 );
    REQUIRE( parsed.rules == 1 );
    std::vector<style_property> properties;
    for( const transition_spec& t : sheet.at( 0 ).patch.transitions() )
    {
        properties.push_back( t.property );
    }
    CHECK( properties == std::vector<style_property>{ style_property::border_top_color, style_property::border_right_color,
                                                      style_property::border_bottom_color, style_property::border_left_color,
                                                      style_property::border_top_width } );
    CHECK( is_keyframe_animatable( style_property::border_left_color ) );
    CHECK_FALSE( is_keyframe_animatable( style_property::border_left_width ) );
}

TEST_CASE( "枠線: 辺ごとの色のトランジションはその辺だけ動き、並べ直さない" )
{
    text_system text;
    document doc{ text };
    style_sheet sheet;
    REQUIRE( parse_style_sheet( ".b { border: 2px #000000; transition: border-color 1s linear; } .b:hover { border-top-color: #ff0000; }", sheet, "t.nss" ).errors ==
             0 );
    doc.add_style_sheet( sheet );
    layout_style l;
    l.width = length::px( 20.0f );
    l.height = length::px( 20.0f );
    const node b = doc.create( doc.root(), "b", l );
    doc.update( glm::vec2( 100.0f ), 1.0f, 0.0f );
    doc.set_state( b, state_bit::hover, true );
    doc.update( glm::vec2( 100.0f ), 1.0f, 0.0f );
    doc.update( glm::vec2( 100.0f ), 1.0f, 0.5f );
    const border_style& half = doc.visual( b ).background.border;
    CHECK( half.top.fill.r == doctest::Approx( 128 ).epsilon( 0.02 ) );
    CHECK( half.left.fill.r == 0 );
    CHECK( doc.statistics().laid_out == 0 );
}

TEST_CASE( "scrollbar-gutter: stable なら空け、auto なら空けない。ほかの値は書き間違い" )
{
    const auto apply = []( std::string_view text ) {
        style_patch patch;
        const std::vector<std::string> errors = parse_style_declarations( text, patch );
        layout_style out;
        visual_style unused;
        patch.apply( out, unused, nullptr );
        return std::make_pair( !errors.empty(), out.scrollbar_gutter );
    };
    CHECK( apply( "scrollbar-gutter: stable" ) == std::make_pair( false, true ) );
    CHECK( apply( "scrollbar-gutter: auto" ) == std::make_pair( false, false ) );
    CHECK( apply( "scrollbar-gutter: both" ).first );
}

TEST_CASE_FIXTURE( fixture, "食い違いの知らせ: 規則が C++ の値を別の値で上書きしたら 1 度だけ残す(同じ値・!important・書いていない項目は知らせない)" )
{
    doc.set_report_style_conflicts( true );
    sheet.rule( ".a" ).width( length::px( 20.0f ) ).height( length::px( 5.0f ) );
    sheet.rule( ".b" ).padding( edges::all( 2.0f ) );
    layout_style own;
    own.width = length::px( 10.0f );    // 規則と違う: 知らせる(規則の値になる)
    own.height = length::px( 5.0f );    // 規則と同じ: 知らせない
    const node a = doc.create( doc.root(), "a b", own );
    doc.create( doc.root(), "a", own );   // 同じ規則と項目の組は 1 度だけ
    update();
    CHECK( doc.layout( a ).width == length::px( 20.0f ) );
    REQUIRE( doc.style_conflicts().size() == 1 );
    CHECK( doc.style_conflicts()[ 0 ].selector == ".a" );
    CHECK( doc.style_conflicts()[ 0 ].property == style_property::width );
    CHECK( style_property_name( style_property::width ) == "width" );
}
