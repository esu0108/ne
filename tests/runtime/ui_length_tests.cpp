// 式(calc・min・max・clamp)、画面の大きさの単位(vw・vh)、中身の大きさ(fit-content など)、縦横別の overflow、z-index。
// どれも .nss の書き方から並べた・描いた結果までを確かめる

#include "ne/ui/document.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/font.h"
#include "ne/ui/font_library.h"
#include "ne/ui/interaction.h"
#include "ne/ui/style_sheet.h"
#include "support/read_file.h"
#include "support/ui_input.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::ui;

namespace
{
    struct length_fixture
    {
        text_system text_engine;
        font_library fonts;
        document doc{ text_engine };
        style_sheet sheet;
        std::unique_ptr<font> loaded;

        length_fixture()
        {
            doc.edit_layout( doc.root() ).align_items = align::start;
            doc.set_style_sheet( &sheet );
        }

        void load( std::string_view nss )
        {
            sheet.clear();
            const style_parse_result r = parse_style_sheet( nss, sheet, "length.nss" );
            CHECK( r.messages.empty() );
            update();
        }
        void update( glm::vec2 viewport = { 1000.0f, 800.0f }, float scale = 1.0f ) { doc.update( viewport, scale ); }
        glm::vec2 size( node n ) const { return doc.bounds( n ).size(); }

        void use_font()
        {
            auto f = font::from_font_file( ne::test::read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" ), { .weight = 400.0f } );
            REQUIRE( f.has_value() );
            loaded = std::make_unique<font>( std::move( f ).value() );
            fonts.add( "body", *loaded );
            doc.set_fonts( fonts );
        }
    };
}

// --- 式 ---

TEST_CASE_FIXTURE( length_fixture, "式: 割合とピクセルの和を、親の大きさが変わっても保つ。min・max・clamp は範囲に収める" )
{
    const node parent = doc.create( doc.root(), "parent" );
    const node child = doc.create( parent, "child" );
    float room = 400.0f;
    const auto width = [ & ]( std::string_view value, float scale = 1.0f ) {
        load( ".parent { width: " + std::to_string( room ) + "px; height: 100px; } .child { flex-shrink: 0; width: " + std::string( value ) + "; }" );
        update( { 2000.0f, 800.0f }, scale );
        return size( child ).x;
    };
    CHECK( width( "calc( 100% - 20px )" ) == doctest::Approx( 380.0f ) );
    CHECK( width( "calc( 100% - 20px )", 2.0f ) == doctest::Approx( 760.0f ) );
    CHECK( width( "calc( ( 100% - 20px ) / 2 )" ) == doctest::Approx( 190.0f ) );
    CHECK( width( "calc( 50% + 2 * 10px + 25% )" ) == doctest::Approx( 320.0f ) );
    CHECK( width( "calc( 200px - 25% )" ) == doctest::Approx( 100.0f ) );
    CHECK( width( "min( 100%, 320px )" ) == doctest::Approx( 320.0f ) );
    CHECK( width( "min( 100%, 320px )", 2.0f ) == doctest::Approx( 640.0f ) );
    CHECK( width( "calc( min( 100%, 320px ) - 20px )" ) == doctest::Approx( 300.0f ) );
    CHECK( width( "calc( 500px - min( 100%, 320px ) )" ) == doctest::Approx( 180.0f ) );
    CHECK( width( "max( 50%, 10px, 220px )" ) == doctest::Approx( 220.0f ) );
    CHECK( width( "CLAMP( 100px, 50%, 300px )" ) == doctest::Approx( 200.0f ) );
    room = 100.0f;
    CHECK( width( "min( 100%, 320px )" ) == doctest::Approx( 100.0f ) );
    CHECK( width( "clamp( 80px, 50%, 300px )" ) == doctest::Approx( 80.0f ) );
    CHECK( width( "clamp( 80px, 50%, 40px )" ) == doctest::Approx( 80.0f ) );   // 下限が勝つ(CSS と同じ)
    room = 1000.0f;
    CHECK( width( "clamp( 80px, 50%, 300px )" ) == doctest::Approx( 300.0f ) );
    CHECK( width( "calc( 10px - 200% )" ) == 0.0f );   // 負の大きさにはならない
}

TEST_CASE_FIXTURE( length_fixture, "式: 長さ・数・位置・ずらしのどの項目でも書け、変数と em も使える" )
{
    const node parent = doc.create( doc.root(), "parent" );
    const node a = doc.create( parent, "a" );
    load( "$space: 8px; .parent { width: 200px; height: 100px; font-size: 20px; padding: calc( $space * 2 ) $space; gap: calc( 1em / 2 ); }"
          ".a { position: absolute; left: calc( 100% - 30px ); top: calc( 50% + 1em ); width: 30px; height: 10px; opacity: calc( 1 / 4 );"
          " translate: calc( -50% + 5px ) 0; flex: calc( 1 + 1 ) 1 calc( 50% - 10px ); border-radius: max( 2px, 3px ); }" );
    CHECK( doc.layout( parent ).padding.top == 16.0f );
    CHECK( doc.layout( parent ).padding.left == 8.0f );
    CHECK( doc.layout( parent ).gap == glm::vec2( 10.0f ) );
    CHECK( doc.bounds( a ).min == glm::vec2( 170.0f, 70.0f ) );
    CHECK( doc.visual( a ).opacity == doctest::Approx( 0.25f ) );
    CHECK( doc.screen_transform( a ).offset.x == doctest::Approx( -10.0f ) );
    CHECK( doc.layout( a ).flex_grow == 2.0f );
    CHECK( doc.layout( a ).flex_basis == length::percent( 50.0f, -10.0f ) );
    CHECK( doc.visual( a ).background.radius == corner_radii::all( 3.0f ) );
}

TEST_CASE( "式: 書き間違い・0 の割り算・長さどうしの積・深すぎる入れ子は読まない" )
{
    style_sheet sheet;
    const std::string deep = std::string( 200, '(' ) + "1px" + std::string( 200, ')' );
    for( const std::string& value : { std::string( "calc( 1px + )" ), std::string( "calc()" ), std::string( "calc( 1px / 0 )" ), std::string( "calc( 2px * 3px )" ),
                                      std::string( "calc( 1px, 2px )" ), std::string( "clamp( 1px, 2px )" ), std::string( "calc( 4 / 2px )" ), "calc" + deep } )
    {
        CAPTURE( value );
        sheet.clear();
        CHECK( parse_style_sheet( ".a { width: " + value + "; }", sheet ).errors == 1 );
    }
}

// --- 画面の大きさの単位 ---

TEST_CASE_FIXTURE( length_fixture, "vw・vh・vmin・vmax: 画面の大きさ(論理ピクセル)に合わせ、画面が変わったときだけ計算し直す" )
{
    const node a = doc.create( doc.root(), "a" );
    const node text = doc.create_text( a, "x" );
    load( ".a { width: 50vw; height: 10vh; padding: 1vmin 1vmax; font-size: 2vw; flex-shrink: 0; }" );
    CHECK( size( a ) == glm::vec2( 500.0f, 80.0f ) );
    CHECK( doc.layout( a ).padding.top == doctest::Approx( 8.0f ) );
    CHECK( doc.layout( a ).padding.left == doctest::Approx( 10.0f ) );
    CHECK( doc.text_settings( text )->size == doctest::Approx( 20.0f ) );
    update();
    CHECK( doc.statistics().restyled == 0 );
    update( { 600.0f, 1000.0f } );
    CHECK( size( a ) == glm::vec2( 300.0f, 100.0f ) );
    CHECK( doc.text_settings( text )->size == doctest::Approx( 12.0f ) );
    update( { 1200.0f, 2000.0f }, 2.0f );   // 倍率が 2 でも、論理ピクセルの大きさは同じ
    CHECK( doc.statistics().restyled == 0 );
    CHECK( size( a ) == glm::vec2( 600.0f, 200.0f ) );

    load( ".a { width: min( 320px, 90vw ); height: 10px; }" );
    update( { 1000.0f, 800.0f } );
    CHECK( size( a ).x == 320.0f );
    update( { 200.0f, 800.0f } );
    CHECK( size( a ).x == doctest::Approx( 180.0f ) );
    load( ".a { width: 50px; }" );   // 使わなくなれば、画面が変わっても計算し直さない
    update( { 500.0f, 500.0f } );
    update( { 600.0f, 500.0f } );
    CHECK( doc.statistics().restyled == 0 );
}

// --- 中身の大きさ ---

TEST_CASE_FIXTURE( length_fixture, "fit-content・min-content・max-content: 引き伸ばさず中身の大きさにする(Flexbox・Grid・absolute)" )
{
    use_font();
    const node parent = doc.create( doc.root(), "parent" );
    const node child = doc.create( parent, "child" );
    const node text = doc.create_text( child, "aaa bbb" );
    doc.set_classes( text, "t" );
    const std::string common = ".t { font-size: 20px; line-height: 1; } .parent { width: 300px; height: 200px; } ";
    const auto measure = [ & ]( const std::string& parent_rule, const std::string& child_rule ) {
        load( common + ".parent { " + parent_rule + " } .child { " + child_rule + " }" );
        return size( child );
    };
    const std::string column = "flex-direction: column;";
    CHECK( measure( column, "" ).x == 300.0f );   // 既定は引き伸ばす
    const glm::vec2 one_line = measure( column, "width: max-content;" );
    CHECK( one_line.x < 100.0f );
    CHECK( one_line.y == 20.0f );
    CHECK( measure( column, "width: fit-content;" ) == one_line );
    const glm::vec2 narrow = measure( column, "width: min-content;" );
    CHECK( narrow.x < one_line.x );
    CHECK( narrow.y == 40.0f );   // 語の間で折り返す
    CHECK( measure( "display: grid;", "width: fit-content; height: fit-content;" ) == one_line );
    CHECK( measure( "", "position: absolute; left: 0; right: 0; width: fit-content;" ) == one_line );
    CHECK( measure( "", "height: fit-content;" ).y == 20.0f );   // 横並びでは縦に引き伸ばさない
    // 使える幅が狭ければ、fit-content は折り返し、max-content ははみ出す
    const std::string tight = column + " width: " + std::to_string( narrow.x + 2.0f ) + "px;";
    CHECK( measure( tight, "width: fit-content;" ).y == 40.0f );
    CHECK( measure( tight, "width: max-content;" ) == one_line );
    CHECK( measure( column, "width: max-content; max-width: " + std::to_string( narrow.x + 2.0f ) + "px;" ).y == 40.0f );
}

// --- overflow ---

TEST_CASE_FIXTURE( length_fixture, "overflow-x・overflow-y: 書いた向きだけスクロールし、片方だけの visible は scroll とみなす(CSS と同じ)" )
{
    const node view = doc.create( doc.root(), "view" );
    const node content = doc.create( view, "content" );
    const auto range = [ & ]( std::string_view rule ) {
        load( ".view { width: 100px; height: 100px; " + std::string( rule ) + " } .content { width: 300px; height: 400px; flex-shrink: 0; }" );
        return doc.scroll_range( view );
    };
    CHECK( range( "overflow: scroll;" ) == glm::vec2( 200.0f, 300.0f ) );
    CHECK( range( "overflow: hidden auto;" ) == glm::vec2( 0.0f, 300.0f ) );
    CHECK( range( "overflow-x: scroll; overflow-y: hidden;" ) == glm::vec2( 200.0f, 0.0f ) );
    CHECK( range( "overflow-y: auto;" ) == glm::vec2( 200.0f, 300.0f ) );
    CHECK( range( "overflow: visible;" ) == glm::vec2( 0.0f ) );
    CHECK( range( "overflow: hidden;" ) == glm::vec2( 0.0f ) );

    (void)range( "overflow: hidden scroll;" );
    CHECK_FALSE( doc.scrollbar( view, 0 ).has_value() );
    REQUIRE( doc.scrollbar( view, 1 ).has_value() );
    CHECK( doc.scrollbar( view, 1 )->track.max.y == doctest::Approx( 97.0f ) );   // 横のスクロールバーの分は空けない
    doc.set_scroll( view, glm::vec2( 50.0f, 60.0f ) );
    CHECK( doc.scroll( view ) == glm::vec2( 0.0f, 60.0f ) );
    CHECK( doc.hit_test( { 150.0f, 50.0f } ) != content );   // 切り抜きは両方の向き

    // ホイールは、ずらせる向きに
    interaction input( doc, { .smooth_scroll_time = 0.0f } );
    (void)range( "overflow: scroll hidden;" );
    platform::input_state wheel = test::at( { 50.0f, 50.0f } );
    wheel.wheel = -1.0f;
    input.process( wheel, {}, 0.0f );
    CHECK( doc.scroll( view ) == glm::vec2( 48.0f, 0.0f ) );

    // C++ からは 1 つの値で両方
    CHECK( layout_style{ .overflow = overflow::hidden }.overflow == overflow_axes( overflow::hidden, overflow::hidden ) );
}

// --- z-index ---

TEST_CASE_FIXTURE( length_fixture, "z-index: 兄弟の中の描く順と当たり判定の順を変え、並びと子の外は変えない" )
{
    // 同じ場所に重ねる
    const node a = doc.create( doc.root(), "box a" );
    doc.create( a, "box inside" );
    const node b = doc.create( doc.root(), "box b" );
    const node c = doc.create( doc.root(), "box c" );
    const std::string base = ".box { position: absolute; left: 0; top: 0; width: 50px; height: 50px; }"
                             ".a { background: #000001; } .inside { background: #000002; } .b { background: #000003; } .c { background: #000004; } ";
    const auto painted = [ & ] {
        draw_list list;
        doc.paint( list );
        std::vector<u32> order;
        for( const auto& p : list.primitives() )
        {
            order.push_back( ( p.color >> 16 ) & 0xffu );   // 青の成分
        }
        return order;
    };
    const glm::vec2 point( 10.0f, 10.0f );
    load( base );
    const std::vector<u32> natural = painted();
    REQUIRE( natural.size() == 4 );
    CHECK( doc.hit_test( point ) == c );

    load( base + ".b { z-index: 1; }" );
    CHECK( painted() == std::vector<u32>{ natural[ 0 ], natural[ 1 ], natural[ 3 ], natural[ 2 ] } );
    CHECK( doc.hit_test( point ) == b );
    CHECK( doc.bounds( b ).min == glm::vec2( 0.0f ) );

    load( base + ".c { z-index: -1; } .inside { z-index: 9; }" );   // 子は親の兄弟を越えない。負なら後ろへ
    CHECK( painted() == std::vector<u32>{ natural[ 3 ], natural[ 0 ], natural[ 1 ], natural[ 2 ] } );
    CHECK( doc.hit_test( point ) == b );

    load( base + ".a, .c { z-index: 2; } .b { z-index: auto; }" );   // 同じなら要素の順
    CHECK( painted() == std::vector<u32>{ natural[ 2 ], natural[ 0 ], natural[ 1 ], natural[ 3 ] } );
    CHECK( doc.hit_test( point ) == c );

    // クラスで変えたら、前の描画の使い回しをせずに順が変わる
    load( base + ".b.top { z-index: 3; }" );
    CHECK( painted() == natural );
    doc.add_class( b, "top" );
    update();
    CHECK( painted() == std::vector<u32>{ natural[ 0 ], natural[ 1 ], natural[ 3 ], natural[ 2 ] } );
}

TEST_CASE( "z-index: 整数だけを読む" )
{
    style_sheet sheet;
    CHECK( parse_style_sheet( ".a { z-index: 1.5; }", sheet ).errors == 1 );
    CHECK( parse_style_sheet( ".a { z-index: 2px; }", sheet ).errors == 1 );
    CHECK( parse_style_sheet( ".a { z-index: calc( 1 + 2 ); }", sheet ).errors == 0 );
}
