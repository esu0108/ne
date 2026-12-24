// 線のアイコン(ne/ui/icons.h): 表、アプリが足すもの、経路の読み方、描く範囲、.nui の <icon>

#include "ne/ui/document.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/icons.h"
#include "ne/ui/markup.h"
#include "ne/ui/text.h"

#include <doctest/doctest.h>

#include <string>

using namespace ne;
using namespace ne::ui;

TEST_CASE( "icons: 組み込みのアイコンはどれも読めて、格子(24×24)の中に収まる" )
{
    REQUIRE_FALSE( icon_names().empty() );
    for( const std::string_view name : icon_names() )
    {
        CAPTURE( name );
        const icon_shape* icon = find_icon( name );
        REQUIRE( icon != nullptr );
        CHECK_FALSE( icon->segments.empty() );
        for( const icon_shape::segment& g : icon->segments )
        {
            const int count = g.type == icon_shape::segment::kind::circle ? 1 : g.type == icon_shape::segment::kind::line ? 2 : 3;
            for( int i = 0; i < count; ++i )
            {
                CHECK( g.points[ i ].x >= 0.0f );
                CHECK( g.points[ i ].x <= icon_grid );
                CHECK( g.points[ i ].y >= 0.0f );
                CHECK( g.points[ i ].y <= icon_grid );
            }
            if( g.type == icon_shape::segment::kind::circle )
            {
                CHECK( g.points[ 0 ].x - g.points[ 1 ].x >= 0.0f );
                CHECK( g.points[ 0 ].x + g.points[ 1 ].x <= icon_grid );
            }
        }
    }
    CHECK( find_icon( "no-such-icon" ) == nullptr );
}

TEST_CASE( "icons: 経路の書き方(M・L・Q・Z・O)。読めない所で止める" )
{
    using kind = icon_shape::segment::kind;
    const icon_shape triangle = parse_icon_path( "M1 2 L3 4, 5 6 Z" );   // 区切りは空白かカンマ。L の後の点は続けて書けない
    REQUIRE( triangle.segments.size() == 1 );   // "5 6" は命令ではないので、そこで止める
    const icon_shape closed = parse_icon_path( "M1 2 L3 4 L5 2 Z" );
    REQUIRE( closed.segments.size() == 3 );
    CHECK( closed.segments[ 2 ].points[ 1 ] == glm::vec2( 1.0f, 2.0f ) );   // Z は始点へ
    const icon_shape curve = parse_icon_path( "M0 0 Q5 10 10 0 O 12 12 3" );
    REQUIRE( curve.segments.size() == 2 );
    CHECK( curve.segments[ 0 ].type == kind::quadratic );
    CHECK( curve.segments[ 0 ].points[ 2 ] == glm::vec2( 10.0f, 0.0f ) );
    CHECK( curve.segments[ 1 ].type == kind::circle );
    CHECK( curve.segments[ 1 ].points[ 1 ].x == 3.0f );
    CHECK( parse_icon_path( "" ).segments.empty() );
}

TEST_CASE( "icons: 箱の内側の正方形(中央)に描き、線は箱から太さの半分より外へ出ない" )
{
    draw_list list;
    const rect box{ glm::vec2( 100.0f, 50.0f ), glm::vec2( 132.0f, 66.0f ) };   // 横長: 16×16 の正方形を中央に
    for( const std::string_view name : icon_names() )
    {
        list.clear();
        paint_icon( list, *find_icon( name ), box, color::white() );
        CAPTURE( name );
        REQUIRE_FALSE( list.primitives().empty() );
        const float slack = icon_stroke_width * 16.0f / icon_grid;   // 線の太さ(半分 + 丸い端)
        for( const auto& p : list.primitives() )
        {
            CHECK( p.rect.x >= 108.0f - slack - 0.01f );
            CHECK( p.rect.z <= 124.0f + slack + 0.01f );
            CHECK( p.rect.y >= 50.0f - slack - 0.01f );
            CHECK( p.rect.w <= 66.0f + slack + 0.01f );
        }
    }
    list.clear();
    paint_icon( list, *find_icon( "play" ), box, color::transparent() );   // 透明なら描かない
    CHECK( list.primitives().empty() );
}

TEST_CASE( "icons: .nui の <icon> は線のアイコンの要素(色は文字の色、押すと囲む要素が選ばれる)" )
{
    const markup_parse_result parsed = parse_markup( R"(<box id="button" style="padding: 10px"><icon id="i" name="play" style="width: 16px; height: 16px"/></box>)" );
    CHECK( parsed.errors == 0 );
    const markup_element& icon = parsed.markup.elements()[ parsed.markup.elements()[ parsed.markup.roots()[ 0 ] ].children[ 0 ] ];
    CHECK( icon.kind == markup_kind::icon );
    CHECK( icon.icon == "play" );
    CHECK( parse_markup( R"(<box name="x"/>)" ).errors == 1 );   // name は template と icon だけ

    text_system text;
    document doc( text );
    doc.edit_layout( doc.root() ).align_items = align::start;
    const markup_instance made = parsed.markup.instantiate( doc, doc.root() );
    doc.edit_visual( made.find( "button" ) ).text_color = color::rgb( 0xFF0000 );
    doc.update( glm::vec2( 200.0f ), 1.0f );
    CHECK( doc.bounds( made.find( "i" ) ).width() == doctest::Approx( 16.0f ) );
    draw_list list;
    doc.paint( list );
    REQUIRE_FALSE( list.primitives().empty() );
    CHECK( list.primitives().back().color == color::rgb( 0xFF0000 ).packed() );   // 先祖の文字の色
    CHECK( doc.hit_test( glm::vec2( 18.0f ) ) == made.find( "button" ) );       // アイコンの上でも囲む要素

    const node unknown = doc.create_icon( doc.root(), "no-such-icon", { .width = length::px( 16.0f ), .height = length::px( 16.0f ) } );
    doc.update( glm::vec2( 200.0f ), 1.0f );
    list.clear();
    doc.paint( list );   // 知らない名前は何も描かない(ログに出す)
    CHECK( doc.alive( unknown ) );
}

TEST_CASE( "icons: アプリのアイコンを足すと .nui と C++ で使える。もう一度渡すと形を替え、組み込みのものは替えない" )
{
    const auto segments = []( std::string_view name ) { return find_icon( name ) != nullptr ? find_icon( name )->segments.size() : 0u; };
    const std::size_t built_in = icon_names().size();
    const std::size_t play = segments( "play" );
    {
        const std::string name = "test-app-icon";   // 名前と形はコピーする
        const std::string path = "M4 4 L20 20";
        const icon_source icons[] = { { name, path }, { "play", "M0 0 L1 1" } };
        add_icons( icons );
    }
    CHECK( icon_names().size() == built_in + 1 );
    CHECK( icon_names().back() == "test-app-icon" );
    CHECK( segments( "test-app-icon" ) == 1 );
    CHECK( segments( "play" ) == play );

    text_system text;
    document doc( text );
    const node made = doc.create_icon( doc.root(), "test-app-icon", { .width = length::px( 24.0f ), .height = length::px( 24.0f ) } );
    doc.update( glm::vec2( 100.0f ), 1.0f );
    const auto drawn = [ & ] {
        draw_list list;
        doc.paint( list );
        return list.primitives().size();
    };
    CHECK( doc.alive( made ) );
    const std::size_t before = drawn();
    CHECK( before > 0 );
    const icon_source replaced[] = { { "test-app-icon", "M4 4 L20 20 M4 20 L20 4" } };
    add_icons( replaced );
    CHECK( icon_names().size() == built_in + 1 );
    CHECK( segments( "test-app-icon" ) == 2 );
    CHECK( drawn() > before );   // 作ってある要素も新しい形になる
}
