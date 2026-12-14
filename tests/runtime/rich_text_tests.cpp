// リッチテキスト: 書き方の読み方と、document での範囲ごとのスタイル(タグ、<span class> の規則、文の中の画像)。

#include "ne/ui/document.h"
#include "ne/ui/font_library.h"
#include "support/read_file.h"
#include "ne/ui/rich_text.h"
#include "ne/ui/style_sheet.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <vector>

using namespace ne;
using namespace ne::ui;

namespace
{
    const font& japanese()
    {
        static const font f = [] {
            const std::filesystem::path path = std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf";
            const std::vector<std::byte> bytes = ne::test::read_file( path );
            auto r = font::from_font_file( bytes, { .weight = 400.0f } );
            REQUIRE_MESSAGE( r.has_value(), "tests/assets のフォントを読めません" );
            return std::move( r ).value();
        }();
        return f;
    }

    struct fixture
    {
        text_system text;
        font_library fonts;
        document doc{ text };
        style_sheet sheet;

        fixture()
        {
            fonts.add( "body", japanese() );
            doc.set_fonts( fonts );
            doc.edit_layout( doc.root() ).align_items = align::start;
            doc.set_style_sheet( &sheet );
        }

        void update() { doc.update( glm::vec2( 1000.0f ), 1.0f ); }
    };

    std::vector<u32> glyph_styles( const text_layout& layout )
    {
        std::vector<u32> out;
        for( const text_glyph& g : layout.glyphs() )
        {
            out.push_back( g.style );
        }
        return out;
    }
}

TEST_CASE( "リッチテキスト: タグを除いた文字列と、重ならない範囲。入れ子は重ね、大きさは掛け合わせる" )
{
    const rich_text r = parse_rich_text( "a<b>b<color=#f80>c</color><size=2><size=1.5>d</size></size></b>e" );
    CHECK( r.errors == 0 );
    CHECK( r.text == "abcde" );
    REQUIRE( r.spans.size() == 3 );
    CHECK( r.spans[ 0 ] == rich_text_span{ 1, 2, { .weight = 700.0f } } );
    CHECK( r.spans[ 1 ].first == 2 );
    CHECK( r.spans[ 1 ].end == 3 );
    CHECK( r.spans[ 1 ].format.weight == 700.0f );
    CHECK( r.spans[ 1 ].format.fill == color::rgb( 0xFF8800 ) );
    CHECK( r.spans[ 2 ].format.scale == doctest::Approx( 3.0f ) );
    CHECK( r.spans[ 2 ].format.weight == 700.0f );

    // 同じ形式が続けば1つの範囲。下線・取り消し線・太さの値・class
    const rich_text s = parse_rich_text( "<u>x</u><u>y</u> <s><w=600>z</w></s> <span class=\"fire big\">f</span>" );
    CHECK( s.errors == 0 );
    REQUIRE( s.spans.size() == 3 );
    CHECK( s.spans[ 0 ] == rich_text_span{ 0, 2, { .underline = true } } );
    CHECK( s.spans[ 1 ].format.strikeout == true );
    CHECK( s.spans[ 1 ].format.weight == 600.0f );
    CHECK( s.spans[ 2 ].format.classes == std::vector<u32>{ class_id( "fire" ), class_id( "big" ) } );
}

TEST_CASE( "リッチテキスト: 画像は U+FFFC の1字の範囲で、外のスタイルも持つ。<< は <、読めないタグは文字のまま" )
{
    const rich_text r = parse_rich_text( "<b>x<img=coin>y</b><img=gem/>" );
    CHECK( r.errors == 0 );
    CHECK( r.text == std::string( "x" ) + std::string( object_replacement_character ) + "y" + std::string( object_replacement_character ) );
    REQUIRE( r.spans.size() == 4 );
    CHECK( r.spans[ 0 ] == rich_text_span{ 0, 1, { .weight = 700.0f } } );
    CHECK( r.spans[ 1 ].first == 1 );
    CHECK( r.spans[ 1 ].end == 4 );
    CHECK( r.spans[ 1 ].format.image == "coin" );
    CHECK( r.spans[ 1 ].format.weight == 700.0f );
    CHECK( r.spans[ 2 ] == rich_text_span{ 4, 5, { .weight = 700.0f } } );
    CHECK( r.spans[ 3 ].format.image == "gem" );
    CHECK_FALSE( r.spans[ 3 ].format.weight );

    const rich_text e = parse_rich_text( "1 << 2 <nope>a</nope> <w=9999>b <color=reddish>c <size=0>d</x> <img> <span>e" );
    CHECK( e.errors == 8 );
    CHECK( e.text == "1 < 2 <nope>a</nope> <w=9999>b <color=reddish>c <size=0>d</x> <img> <span>e" );
    CHECK( e.spans.empty() );

    // 閉じタグは一番近い同じ名前を閉じ、間のタグも閉じる。閉じなければ終わりまで
    const rich_text c = parse_rich_text( "<b>a<u>b</b>c<s>d" );
    CHECK( c.errors == 0 );
    CHECK( c.text == "abcd" );
    REQUIRE( c.spans.size() == 3 );
    CHECK( c.spans[ 1 ] == rich_text_span{ 1, 2, { .weight = 700.0f, .underline = true } } );
    CHECK( c.spans[ 2 ] == rich_text_span{ 3, 4, { .strikeout = true } } );
    CHECK( parse_rich_text( "a<b" ).text == "a<b" );
}

TEST_CASE_FIXTURE( fixture, "document: リッチテキストの範囲ごとに太さ・大きさで並べ、色と下線で描く" )
{
    const node t = doc.create_rich_text( doc.root(), "a<b>b</b><size=2>c</size><color=#ff0000><u>d</u></color>", { .size = 20.0f } );
    update();
    CHECK( doc.text( t ) == "abcd" );
    const text_layout* layout = doc.text_layout_of( t );
    REQUIRE( layout );
    CHECK( glyph_styles( *layout ) == std::vector<u32>{ 0, 1, 2, 3 } );
    CHECK( layout->lines()[ 0 ].height == doctest::Approx( 52.0f ) );   // 40 × 1.3

    draw_list list;
    doc.paint( list );
    std::vector<u32> colors;
    u32 boxes = 0;
    for( const shader::ui_primitive& p : list.primitives() )
    {
        if( p.kind == shader::ui_kind_glyph )
        {
            colors.push_back( p.color );
        }
        boxes += p.kind == shader::ui_kind_box ? 1 : 0;
    }
    REQUIRE( colors.size() == 4 );
    CHECK( colors[ 0 ] == color::white().packed() );
    CHECK( colors[ 3 ] == color::rgb( 0xFF0000 ).packed() );
    CHECK( boxes == 1 );   // d の下線

    // 形式なしに戻す
    doc.set_text( t, "abcd" );
    update();
    CHECK( glyph_styles( *doc.text_layout_of( t ) ) == std::vector<u32>{ 0, 0, 0, 0 } );
    CHECK( doc.text_layout_of( t )->lines()[ 0 ].height == doctest::Approx( 26.0f ) );
}

TEST_CASE_FIXTURE( fixture, "document: <span class> は .nss の規則でスタイルを決め、タグが上に重なる。色だけなら並べ直さない" )
{
    const style_parse_result r = parse_style_sheet( R"(
        .fire { color: #ff8800; font-weight: bold; text-decoration: underline; }
        .row:hover .fire { color: #ffff00; }
        .big { font-size: 40px; }
    )",
                                                    sheet, "rich.nss" );
    CHECK( r.errors == 0 );
    const node row = doc.create( doc.root(), "row" );
    const node t = doc.create_rich_text( row, "<span class=fire>炎</span>の<span class=\"fire big\"><color=#00ff00>剣</color></span>", { .size = 20.0f } );
    update();
    const text_layout* layout = doc.text_layout_of( t );
    REQUIRE( layout );
    REQUIRE( layout->glyphs().size() == 3 );
    CHECK( glyph_styles( *layout ) == std::vector<u32>{ 1, 0, 2 } );
    CHECK( layout->lines()[ 0 ].height == doctest::Approx( 52.0f ) );
    const text_layout plain = text.layout( "炎", std::vector<const font*>{ &japanese() }, { .size = 20.0f } );
    CHECK( layout->glyphs()[ 0 ].data != plain.glyphs()[ 0 ].data );   // 太字

    const auto glyph_colors = [ & ] {
        draw_list list;
        doc.paint( list );
        std::vector<u32> colors;
        for( const shader::ui_primitive& p : list.primitives() )
        {
            if( p.kind == shader::ui_kind_glyph )
            {
                colors.push_back( p.color );
            }
        }
        return colors;
    };
    CHECK( glyph_colors() == std::vector<u32>{ color::rgb( 0xFF8800 ).packed(), color::white().packed(), color::rgb( 0x00FF00 ).packed() } );

    // 文字の要素の先祖の状態で合う規則。色だけなので並べ直さない
    doc.set_state( row, state_bit::hover, true );
    update();
    CHECK( doc.statistics().laid_out == 0 );
    CHECK( glyph_colors()[ 0 ] == color::rgb( 0xFFFF00 ).packed() );
}

TEST_CASE_FIXTURE( fixture, "document: 文の中の画像は登録した大きさの場所を空けて描き、登録を変えると並べ直す" )
{
    const node t = doc.create_rich_text( doc.root(), "x<img=coin>y", { .size = 20.0f } );
    update();
    const text_layout* layout = doc.text_layout_of( t );
    REQUIRE( layout->objects().size() == 1 );
    CHECK( layout->objects()[ 0 ].bounds.width() == doctest::Approx( 20.0f ) );   // 登録が無ければ字の大きさの正方形
    const auto images = [ & ] {
        draw_list list;
        doc.paint( list );
        std::vector<shader::ui_primitive> out;
        for( const shader::ui_primitive& p : list.primitives() )
        {
            if( p.kind == shader::ui_kind_image )
            {
                out.push_back( p );
            }
        }
        return out;
    };
    CHECK( images().empty() );   // 場所だけ

    doc.set_inline_image( "coin", 42, glm::vec2( 30.0f, 24.0f ) );
    update();
    layout = doc.text_layout_of( t );
    REQUIRE( layout->objects().size() == 1 );
    CHECK( layout->objects()[ 0 ].bounds.width() == doctest::Approx( 30.0f ) );
    const auto drawn = images();
    REQUIRE( drawn.size() == 1 );
    CHECK( drawn[ 0 ].texture == 42 );
    CHECK( drawn[ 0 ].rect.z - drawn[ 0 ].rect.x == doctest::Approx( 30.0f ) );

    // テクスチャだけ変えたら並べ直さない
    doc.set_inline_image( "coin", 43, glm::vec2( 30.0f, 24.0f ) );
    update();
    CHECK( doc.statistics().laid_out == 0 );
    CHECK( images()[ 0 ].texture == 43 );
}
