// タイトルバーを自分で描く: 当たり判定の分け方(platform::classify_title_bar_point)と ui::title_bar の並べ方・操作・マーク。
// フォントを読まないので題名の文字の大きさは 0。

#include "ne/platform/title_bar.h"
#include "ne/ui/title_bar.h"
#include "support/pointer_input.h"

#include <doctest/doctest.h>

#include <algorithm>

using namespace ne;
using namespace ne::ui;
using namespace ne::test;
using platform::pixel_rect;
using platform::title_bar_hit;
using platform::title_bar_layout;

namespace
{
    title_bar_layout sample_layout()
    {
        title_bar_layout l;
        l.height = 32;
        l.minimize = { 862, 0, 908, 32 };
        l.maximize = { 908, 0, 954, 32 };
        l.close = { 954, 0, 1000, 32 };
        l.interactive = { { 100, 4, 180, 28 } };
        return l;
    }

    u32 count_lines( const draw_list& list )
    {
        return static_cast<u32>( std::count_if( list.primitives().begin(), list.primitives().end(),
                                                []( const shader::ui_primitive& p ) { return p.kind == shader::ui_kind_line; } ) );
    }

    constexpr glm::vec2 viewport( 1000.0f, 600.0f );
}

TEST_CASE( "タイトルバーの当たり判定: 上の縁、ボタン、帯の中の UI、帯の空いた所、帯の外" )
{
    const title_bar_layout l = sample_layout();
    constexpr i32 width = 1000;
    constexpr i32 border = 8;
    CHECK( classify_title_bar_point( l, 500, 2, width, border ) == title_bar_hit::top );
    CHECK( classify_title_bar_point( l, 3, 2, width, border ) == title_bar_hit::top_left );
    CHECK( classify_title_bar_point( l, 996, 2, width, border ) == title_bar_hit::top_right );   // 閉じるの上でも縁が先
    CHECK( classify_title_bar_point( l, 970, 16, width, border ) == title_bar_hit::close );
    CHECK( classify_title_bar_point( l, 930, 16, width, border ) == title_bar_hit::maximize );
    CHECK( classify_title_bar_point( l, 880, 16, width, border ) == title_bar_hit::minimize );
    CHECK( classify_title_bar_point( l, 120, 16, width, border ) == title_bar_hit::client );    // 帯の中の UI
    CHECK( classify_title_bar_point( l, 500, 16, width, border ) == title_bar_hit::caption );
    CHECK( classify_title_bar_point( l, 500, 32, width, border ) == title_bar_hit::client );    // 帯の下
    CHECK( classify_title_bar_point( l, 500, 300, width, border ) == title_bar_hit::client );
    CHECK( classify_title_bar_point( l, -1, 16, width, border ) == title_bar_hit::client );     // クライアント領域の外
}

TEST_CASE( "タイトルバーの当たり判定: 最大化中(縁 0)は上端までボタンと帯。帯の無いレイアウトはすべて UI" )
{
    const title_bar_layout l = sample_layout();
    CHECK( classify_title_bar_point( l, 500, 0, 1000, 0 ) == title_bar_hit::caption );
    CHECK( classify_title_bar_point( l, 999, 0, 1000, 0 ) == title_bar_hit::close );   // 画面の右上の角で閉じられる
    CHECK( classify_title_bar_point( title_bar_layout{}, 500, 10, 1000, 0 ) == title_bar_hit::client );
}

TEST_CASE( "ui::title_bar: 上端に帯を並べ、ボタンは右端に 46px ずつ。倍率を掛けた物理ピクセルで当たり判定を作る" )
{
    text_system text;
    title_bar bar( text, { .height = 32.0f, .title = "ne" } );
    bar.begin_frame( {}, 0.016f );
    bar.end_frame( viewport, 1.5f, {} );
    const title_bar_layout& l = bar.layout();
    CHECK( l.height == 48 );
    CHECK( l.close == pixel_rect{ 931, 0, 1000, 48 } );   // 46 × 1.5 = 69
    CHECK( l.maximize == pixel_rect{ 862, 0, 931, 48 } );
    CHECK( l.minimize == pixel_rect{ 793, 0, 862, 48 } );
    CHECK( l.interactive.empty() );
    CHECK( bar.height() == 48.0f );
    CHECK( classify_title_bar_point( l, 400, 20, 1000, 0 ) == title_bar_hit::caption );
}

TEST_CASE( "ui::title_bar: content() の子は UI として押せる所。帯の下は選ばない" )
{
    text_system text;
    title_bar bar( text );
    layout_style tab;
    tab.width = length::px( 80.0f );
    tab.height = length::px( 24.0f );
    const node t = bar.doc().create( bar.content(), tab );
    bar.begin_frame( {}, 0.016f );
    bar.end_frame( viewport, 1.0f, {} );
    REQUIRE( bar.layout().interactive.size() == 1 );
    const pixel_rect r = bar.layout().interactive[ 0 ];
    CHECK( r.right - r.left == 80 );
    CHECK( r.bottom - r.top == 24 );
    CHECK( classify_title_bar_point( bar.layout(), r.left + 5, r.top + 5, 1000, 0 ) == title_bar_hit::client );

    bar.begin_frame( at( glm::vec2( static_cast<float>( r.left + 5 ), static_cast<float>( r.top + 5 ) ) ), 0.016f );
    CHECK( bar.input().hovered( t ) );
    CHECK( bar.wants_pointer() );
    bar.end_frame( viewport, 1.0f, {} );
    bar.begin_frame( at( glm::vec2( 500.0f, 300.0f ) ), 0.016f );
    CHECK_FALSE( bar.wants_pointer() );
    bar.end_frame( viewport, 1.0f, {} );
}

TEST_CASE( "ui::title_bar: ボタンを押すと操作を返す(そのフレームだけ)" )
{
    text_system text;
    title_bar bar( text );
    bar.begin_frame( {}, 0.016f );
    bar.end_frame( viewport, 1.0f, {} );
    const auto center = []( const pixel_rect& r ) {
        return glm::vec2( static_cast<float>( r.left + r.right ) * 0.5f, static_cast<float>( r.top + r.bottom ) * 0.5f );
    };
    const pixel_rect buttons[] = { bar.layout().minimize, bar.layout().maximize, bar.layout().close };
    const title_bar_action expected[] = { title_bar_action::minimize, title_bar_action::toggle_maximize, title_bar_action::close };
    for( std::size_t i = 0; i < 3; ++i )
    {
        bar.begin_frame( click_at( center( buttons[ i ] ) ), 0.016f );
        CHECK( bar.action() == expected[ i ] );
        bar.end_frame( viewport, 1.0f, {} );
        bar.begin_frame( at( center( buttons[ i ] ) ), 0.016f );
        CHECK( bar.action() == title_bar_action::none );
        bar.end_frame( viewport, 1.0f, {} );
    }
}

TEST_CASE( "ui::title_bar: 最大化中は「元に戻す」のマーク。選ばれていなければ .inactive でマークも薄く、閉じるに乗ると白" )
{
    text_system text;
    title_bar bar( text );
    bar.begin_frame( {}, 0.016f );
    bar.end_frame( viewport, 1.0f, {} );
    draw_list normal;
    bar.paint( normal );
    CHECK( count_lines( normal ) == 1 + 4 + 2 );   // 最小化・四角・×

    bar.begin_frame( {}, 0.016f );
    bar.end_frame( viewport, 1.0f, { .maximized = true } );
    CHECK( bar.doc().has_class( bar.bar(), "maximized" ) );
    draw_list maximized;
    bar.paint( maximized );
    CHECK( count_lines( maximized ) == 1 + 4 + 4 + 2 );   // 元に戻す: 後ろの四角の4辺と手前の四角

    bar.begin_frame( {}, 0.016f );
    bar.end_frame( viewport, 1.0f, { .active = false } );
    CHECK( bar.doc().has_class( bar.bar(), "inactive" ) );
    draw_list inactive;
    bar.paint( inactive );
    const auto first_line = []( const draw_list& list ) {
        return *std::find_if( list.primitives().begin(), list.primitives().end(),
                              []( const shader::ui_primitive& p ) { return p.kind == shader::ui_kind_line; } );
    };
    CHECK( ( first_line( inactive ).color >> 24 ) < ( first_line( normal ).color >> 24 ) );

    const pixel_rect c = bar.layout().close;
    bar.begin_frame( at( glm::vec2( static_cast<float>( c.left + 10 ), 16.0f ) ), 0.016f );
    bar.end_frame( viewport, 1.0f, { .active = false } );
    draw_list hovered;
    bar.paint( hovered );
    const shader::ui_primitive last = *std::find_if( hovered.primitives().rbegin(), hovered.primitives().rend(),
                                                     []( const shader::ui_primitive& p ) { return p.kind == shader::ui_kind_line; } );
    CHECK( last.color == color::white().packed() );
}
