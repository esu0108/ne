// 文字まわりの追加: 斜体、字の間(letter-spacing)、行数の上限(line-clamp)、空白と改行の扱い(white-space)。
// 並べ方(text_system)と、nss・nui・リッチテキストからの書き方の両方

#include "ne/ui/document.h"
#include "ne/ui/font.h"
#include "ne/ui/font_library.h"
#include "ne/ui/markup.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/text.h"
#include "support/read_file.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::ui;

namespace
{
    using doctest::Approx;

    const font& japanese()
    {
        static const font f = [] {
            auto r = font::from_font_file( ne::test::read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" ), { .weight = 400.0f } );
            REQUIRE_MESSAGE( r.has_value(), "tests/assets のフォントを読めません" );
            return std::move( r ).value();
        }();
        return f;
    }

    // 送り幅。行の終わりのキャレットの位置
    float end_of( const text_layout& l, u32 line = 0 )
    {
        const text_line& t = l.lines()[ line ];
        return l.stops()[ t.first_stop + t.stop_count - 1 ].x;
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

        style_parse_result load( std::string_view nss )
        {
            sheet.clear();
            return parse_style_sheet( nss, sheet, "text.nss" );
        }
        void update() { doc.update( glm::vec2( 1000.0f ), 1.0f ); }
    };
}

// --- 並べ方 ---

TEST_CASE( "斜体: 送り幅は変わらず、字の上は右へ、ベースラインの下は左へ傾く。字のデータは別に作り、太さと組み合わせられる" )
{
    text_system text;
    const font* fonts[] = { &japanese() };
    const text_layout upright = text.layout( "Hg", fonts, { .size = 100.0f } );
    const text_layout italic = text.layout( "Hg", fonts, { .size = 100.0f, .italic = true } );
    REQUIRE( italic.glyphs().size() == 2 );
    CHECK( italic.size().x == Approx( upright.size().x ) );
    const text_glyph& h = upright.glyphs()[ 0 ];
    const text_glyph& slanted = italic.glyphs()[ 0 ];
    CHECK( slanted.data != h.data );
    // H はベースラインの上だけ: 左下は動かず、右上が 高さ × tan( 14° ) だけ出る
    CHECK( slanted.bounds.min.x == Approx( h.bounds.min.x ).epsilon( 0.02 ) );
    CHECK( slanted.bounds.max.x - h.bounds.max.x == Approx( h.bounds.height() * 0.2493f ).epsilon( 0.03 ) );
    CHECK( slanted.bounds.height() == Approx( h.bounds.height() ).epsilon( 0.01 ) );

    const text_layout bold = text.layout( "H", fonts, { .size = 100.0f, .weight = 700.0f } );
    const text_layout both = text.layout( "H", fonts, { .size = 100.0f, .weight = 700.0f, .italic = true } );
    CHECK( both.size().x == Approx( bold.size().x ) );
    CHECK( both.size().x > upright.lines()[ 0 ].width * 0.1f );
    CHECK( both.glyphs()[ 0 ].data != bold.glyphs()[ 0 ].data );
    CHECK( both.glyphs()[ 0 ].data != slanted.data );
    // 戻しても前のデータを使う
    CHECK( text.layout( "H", fonts, { .size = 100.0f } ).glyphs()[ 0 ].data == h.data );
}

TEST_CASE( "字の間: 字の塊の間だけに足し、行の終わりには足さない。右揃えと折り返しもその幅で決める" )
{
    text_system text;
    const font* fonts[] = { &japanese() };
    const text_layout plain = text.layout( "あいうえ", fonts, { .size = 20.0f } );
    const text_layout spaced = text.layout( "あいうえ", fonts, { .size = 20.0f, .letter_spacing = 5.0f } );
    CHECK( plain.size().x == Approx( 80.0f ) );
    CHECK( spaced.size().x == Approx( 95.0f ) );
    CHECK( end_of( spaced ) == Approx( 95.0f ) );
    CHECK( spaced.glyphs()[ 3 ].bounds.min.x - plain.glyphs()[ 3 ].bounds.min.x == Approx( 15.0f ) );
    CHECK( spaced.runs()[ 0 ].x1 == Approx( 95.0f ) );
    CHECK( text.layout( "あいうえ", fonts, { .size = 20.0f, .letter_spacing = -2.0f } ).size().x == Approx( 74.0f ) );

    CHECK( text.layout( "あいうえ", fonts, { .size = 20.0f, .max_width = 95.0f, .letter_spacing = 5.0f } ).lines().size() == 1 );
    const text_layout wrapped = text.layout( "あいうえ", fonts, { .size = 20.0f, .max_width = 94.0f, .align = text_align::end, .letter_spacing = 5.0f } );
    REQUIRE( wrapped.lines().size() == 2 );
    CHECK( end_of( wrapped, 0 ) == Approx( 94.0f ) );   // 右端に揃う
    CHECK( wrapped.min_content_width() == Approx( 20.0f ) );
}

TEST_CASE( "字の間: シェーピングを使い回していても、変われば並べ直す。範囲ごとにも変えられる" )
{
    text_system text;
    const font* fonts[] = { &japanese() };
    shaped_text shaping;
    text_layout out;
    text.layout( out, shaping, "あいう", fonts, { .size = 20.0f } );
    text.layout( out, shaping, "あいう", fonts, { .size = 20.0f, .letter_spacing = 4.0f } );
    CHECK( out.size().x == Approx( 68.0f ) );
    text.layout( out, shaping, "あいう", fonts, { .size = 20.0f, .italic = true } );
    CHECK( out.size().x == Approx( 60.0f ) );
    const text_span middle[] = { { .first = 3, .end = 6, .italic = true, .letter_spacing = 10.0f } };
    text.layout( out, shaping, "あいう", fonts, { .size = 20.0f, .spans = middle } );
    CHECK( out.size().x == Approx( 70.0f ) );
}

TEST_CASE( "行数の上限: 続きがあれば最後の行の終わりが「…」になり、大きさもその行数。収まれば何もしない" )
{
    text_system text;
    const font* fonts[] = { &japanese() };
    const auto lay = [ & ]( std::string_view s, u32 lines ) { return text.layout( s, fonts, { .size = 20.0f, .line_height = 1.5f, .max_width = 100.0f, .max_lines = lines } ); };
    const std::string_view twelve = "あいうえおかきくけこさし";   // 1 行に 5 字
    CHECK( lay( twelve, 0 ).lines().size() == 3 );
    CHECK( lay( twelve, 3 ).lines().size() == 3 );
    CHECK( lay( twelve, 3 ).glyphs().size() == 12 );
    const text_layout two = lay( twelve, 2 );
    REQUIRE( two.lines().size() == 2 );
    CHECK( two.size().y == Approx( 60.0f ) );
    CHECK( two.lines()[ 1 ].glyph_count == 5 );   // 4 字と「…」
    CHECK( two.lines()[ 1 ].width <= 100.1f );
    CHECK( two.lines()[ 1 ].end_byte == twelve.size() );
    CHECK( two.min_content_width() == lay( twelve, 0 ).min_content_width() );

    // 改行の後に続きがあれば、行に余りがあっても「…」を付ける。前の空白は残さない
    const text_layout paragraphs = lay( "あい \nうえ\nお", 1 );
    REQUIRE( paragraphs.lines().size() == 1 );
    CHECK( paragraphs.glyphs().size() == 3 );
    CHECK( paragraphs.lines()[ 0 ].width == Approx( 60.0f ) );
    // 折り返さなくても行数は数える
    CHECK( text.layout( "a\nb\nc", fonts, { .size = 20.0f, .wrap = false, .max_lines = 2 } ).lines().size() == 2 );
}

// --- 書き方 ---

TEST_CASE_FIXTURE( fixture, "nss: font-style・letter-spacing・white-space は子孫へ受け継ぎ、line-clamp は受け継がない" )
{
    const node box = doc.create( doc.root(), "a" );
    const node n = doc.create_text( box, "あい" );
    CHECK( load( ".a { font-size: 20px; font-style: italic; letter-spacing: 0.1em; white-space: pre-line; line-clamp: 2; }" ).messages.empty() );
    update();
    const text_content& t = *doc.text_settings( n );
    CHECK( t.italic );
    CHECK( t.letter_spacing == Approx( 2.0f ) );
    CHECK( t.wrap );
    CHECK( t.collapse == white_space_collapse::preserve_breaks );
    CHECK( t.line_clamp == 0 );
    CHECK( doc.bounds( n ).width() == Approx( 42.0f ) );

    CHECK( load( ".a { font: italic 700 20px body; letter-spacing: normal; white-space: pre; }" ).messages.empty() );
    update();
    CHECK( doc.text_settings( n )->italic );
    CHECK( doc.text_settings( n )->weight == 700.0f );
    CHECK_FALSE( doc.text_settings( n )->wrap );
    CHECK( load( ".a { font-style: italic; font: 20px body; }" ).messages.empty() );
    update();
    CHECK_FALSE( doc.text_settings( n )->italic );   // 省いたら既定に戻す

    for( const char* wrong : { "font-style: slanted", "letter-spacing: 10%", "line-clamp: 0", "line-clamp: 1.5", "white-space: break-spaces" } )
    {
        CAPTURE( wrong );
        const style_parse_result r = load( std::string( ".a { " ) + wrong + "; }" );
        CHECK( r.errors == 1 );
    }
}

TEST_CASE_FIXTURE( fixture, "nss: line-clamp で要素の高さもその行数になる" )
{
    const node n = doc.create_text( doc.root(), "あいうえおかきくけこさし" );
    doc.set_classes( n, "c" );
    load( ".c { width: 100px; font-size: 20px; line-height: 1.5; line-clamp: 2; }" );
    update();
    CHECK( doc.bounds( n ).height() == Approx( 60.0f ) );
    load( ".c { width: 100px; font-size: 20px; line-height: 1.5; }" );
    update();
    CHECK( doc.bounds( n ).height() == Approx( 90.0f ) );
}

TEST_CASE_FIXTURE( fixture, "nui: 書いた空白と改行は、white-space が変わるたびに書いたままの文字から作り直す" )
{
    markup_parse_result parsed = parse_markup( "<box>\n    <text id=\"t\" class=\"w\">\n        一行目  の文&lt;\n        二行目&#10;三行目\n\ta\tb\n    </text>\n</box>", "text.nui" );
    REQUIRE( parsed.errors == 0 );
    const markup_instance made = parsed.markup.instantiate( doc, doc.root() );
    const node n = made.find( "t" );
    const auto shown = [ & ]( const char* value ) {
        load( std::string( ".w { white-space: " ) + value + "; }" );
        update();
        return doc.text( n );
    };
    CHECK( doc.text( n ) == "一行目 の文< 二行目\n三行目 a b" );
    CHECK( shown( "pre-line" ) == "一行目 の文<\n二行目\n三行目\na b" );
    CHECK( shown( "pre-wrap" ) == "        一行目  の文<\n        二行目\n三行目\n        a       b" );
    CHECK( shown( "normal" ) == "一行目 の文< 二行目\n三行目 a b" );
    // C++ で替えた文字は、書いたとおりに出す
    doc.set_text( n, "x  y\nz" );
    CHECK( shown( "pre-line" ) == "x  y\nz" );
    CHECK( shown( "normal" ) == "x  y\nz" );
}

TEST_CASE_FIXTURE( fixture, "リッチテキスト: <i> と <span class> の斜体・字の間。改行を残しても範囲が合う" )
{
    load( ".wide { letter-spacing: 10px; } .slope { font-style: italic; } .lines { white-space: pre-line; font-size: 20px; }" );
    markup_parse_result parsed = parse_markup( "<rich id=\"r\" class=\"lines\">\n  あ<i>い</i>\n  <span class=\"wide slope\">うえ</span>お\n</rich>", "rich.nui" );
    REQUIRE( parsed.errors == 0 );
    const markup_instance made = parsed.markup.instantiate( doc, doc.root() );
    update();
    const node n = made.find( "r" );
    CHECK( doc.text( n ) == "あい\nうえお" );
    CHECK( doc.bounds( n ).width() == Approx( 80.0f ) );   // 2 行目: 3 字と、「う」「え」の後の 10px ずつ
    CHECK( doc.bounds( n ).height() == Approx( 52.0f ) );
}
