// フォントの系統と言語(ne/ui/font_library.h): 並べる順、系統の選び方、言語を変えたときの並べ直し

#include "support/read_file.h"
#include "support/test_assets.h"
#include "ne/app/ui_font_faces.h"
#include "ne/asset/asset_database.h"
#include "ne/asset/font_format.h"
#include "ne/job/job.h"
#include "ne/ui/document.h"
#include "ne/ui/font.h"
#include "ne/ui/font_library.h"
#include "ne/ui/markup.h"
#include "ne/ui/rich_text.h"
#include "ne/ui/style_sheet.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <thread>
#include <vector>

using namespace ne;
using namespace ne::ui;

namespace
{
    using ne::test::read_file;

    // 並べる順だけを見るテストは同じ小さなフォントを別々に読む(フォントの区別はアドレス)
    font small_font()
    {
        auto r = font::from_font_file( read_file( std::filesystem::path( NE_TEST_HARFBUZZ_FONTS ) / "Inconsolata-Regular.abc.ttf" ) );
        REQUIRE( r.has_value() );
        return std::move( r ).value();
    }

    std::vector<const font*> list( std::span<const font* const> fonts )
    {
        return { fonts.begin(), fonts.end() };
    }
}

TEST_CASE( "font_library: 今の言語に合うもの → 言語の無いもの → 残り。同じ組は足した順" )
{
    const font latin = small_font();
    const font jp = small_font();
    const font sc = small_font();
    const font tc = small_font();
    const font kr = small_font();
    font_library fonts;
    fonts.add( "body", latin );
    fonts.add( "body", jp, { "ja" } );
    fonts.add( "body", sc, { "zh-Hans", "zh-CN", "zh-SG", "zh" } );
    fonts.add( "body", tc, { "zh-Hant", "zh-TW", "zh-HK", "zh-MO" } );
    fonts.add( "body", kr, { "ko" } );

    CHECK( list( fonts.fonts( "body" ) ) == std::vector<const font*>{ &latin, &jp, &sc, &tc, &kr } );   // 言語を決めていない
    fonts.set_language( "ja-JP" );
    CHECK( list( fonts.fonts( "body" ) ) == std::vector<const font*>{ &jp, &latin, &sc, &tc, &kr } );
    fonts.set_language( "zh-Hant-TW" );   // 詳しいタグから: zh-hant-tw → zh-hant(TC)。zh(SC)より先
    CHECK( list( fonts.fonts( "body" ) ) == std::vector<const font*>{ &tc, &sc, &latin, &jp, &kr } );
    fonts.set_language( "zh_TW" );
    CHECK( fonts.fonts( "body" ).front() == &tc );
    fonts.set_language( "en-US" );
    CHECK( list( fonts.fonts( "body" ) ) == std::vector<const font*>{ &latin, &jp, &sc, &tc, &kr } );
    CHECK( fonts.language() == "en-US" );
}

TEST_CASE( "font_library: 系統を名前で引き、空か知らない系統は最初に足した系統。バージョンは変えるたびに増える" )
{
    const font a = small_font();
    const font b = small_font();
    font_library fonts;
    CHECK( fonts.fonts().empty() );
    CHECK( fonts.default_family().empty() );
    const u64 empty_version = fonts.version();
    fonts.add( "body", a );
    fonts.add( "title", b );
    fonts.add( "title", a );
    CHECK( fonts.version() > empty_version );
    CHECK( fonts.default_family() == "body" );
    CHECK( list( fonts.fonts( "title" ) ) == std::vector<const font*>{ &b, &a } );   // a は title に足したもの(既定の系統と重なる)
    CHECK( list( fonts.fonts() ) == std::vector<const font*>{ &a } );
    CHECK( list( fonts.fonts( "nope" ) ) == std::vector<const font*>{ &a } );
    CHECK( fonts.contains( "title" ) );
    CHECK_FALSE( fonts.contains( "nope" ) );
    const u64 before = fonts.version();
    fonts.set_language( "ja" );
    CHECK( fonts.version() > before );
}

TEST_CASE( "font_library: document は要素の系統で並べ、言語が変わると並べ直す" )
{
    // abc の字だけのフォントと Noto Sans JP では "abc" の幅が違う
    const font abc = small_font();
    auto noto = font::from_font_file( read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" ) );
    REQUIRE( noto.has_value() );

    text_system text;
    font_library fonts;
    fonts.add( "body", abc, { "en" } );
    fonts.add( "body", noto.value(), { "ja" } );
    fonts.add( "japanese", noto.value() );
    fonts.set_language( "en" );
    document doc( text );
    doc.edit_layout( doc.root() ).align_items = align::start;
    doc.set_fonts( fonts );
    const node body = doc.create_text( doc.root(), "abc", { .size = 40.0f, .wrap = false } );
    const node japanese = doc.create_text( doc.root(), "abc", { .size = 40.0f, .wrap = false, .family = "japanese" } );
    doc.update( glm::vec2( 1000.0f ), 1.0f );
    const float english_width = doc.bounds( body ).width();
    const float japanese_width = doc.bounds( japanese ).width();
    CHECK( english_width != doctest::Approx( japanese_width ) );   // 系統で違うフォント

    fonts.set_language( "ja" );   // document には何もしない。次の update() で並べ直す
    doc.update( glm::vec2( 1000.0f ), 1.0f );
    CHECK( doc.bounds( body ).width() == doctest::Approx( japanese_width ) );
    fonts.set_language( "en" );
    doc.update( glm::vec2( 1000.0f ), 1.0f );
    CHECK( doc.bounds( body ).width() == doctest::Approx( english_width ) );
}

TEST_CASE( "font_library: 範囲のフォント(text_span::fonts)は渡した並びの後ろの番号で、範囲の文字はそこから探す" )
{
    const font abc = small_font();
    auto noto = font::from_font_file( read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" ) );
    REQUIRE( noto.has_value() );
    text_system text;
    const font* base[] = { &abc };
    const font* other[] = { &noto.value() };
    const text_span spans[] = { { .first = 3, .end = 6, .fonts = other } };
    const text_layout layout = text.layout( "abcabc", base, { .size = 20.0f, .spans = spans } );
    REQUIRE( layout.glyphs().size() == 6 );
    CHECK( layout.glyphs()[ 0 ].font == 0 );
    CHECK( layout.glyphs()[ 2 ].font == 0 );
    CHECK( layout.glyphs()[ 3 ].font == 1 );   // 範囲のフォント(渡した並びの後ろ)
    CHECK( layout.glyphs()[ 5 ].font == 1 );
}

TEST_CASE( "font_library: スタイルシートの font-family と、リッチテキストの <font=…> で系統を選ぶ" )
{
    const font abc = small_font();
    auto noto = font::from_font_file( read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" ) );
    REQUIRE( noto.has_value() );
    text_system text;
    font_library fonts;
    fonts.add( "body", abc );
    fonts.add( "japanese", noto.value() );
    document doc( text );
    doc.edit_layout( doc.root() ).align_items = align::start;
    doc.set_fonts( fonts );

    style_sheet sheet;
    const style_parse_result parsed = parse_style_sheet( ".jp { font-family: japanese; } .quoted { font-family: \"japanese\"; } .list { font-family: a, b; }", sheet );
    CHECK( parsed.errors == 1 );   // , で並べない
    doc.add_style_sheet( sheet );

    const text_content content{ .size = 40.0f, .wrap = false };
    const node body = doc.create_text( doc.root(), "abc", content );
    const node jp = doc.create_text( doc.root(), "abc", content );
    doc.set_classes( jp, "jp" );
    const node quoted = doc.create_text( doc.root(), "abc", content );
    doc.set_classes( quoted, "quoted" );
    const node mixed = doc.create_rich_text( doc.root(), "abc<font=japanese>abc</font>", content );
    const node twice = doc.create_text( doc.root(), "abcabc", content );
    doc.update( glm::vec2( 1000.0f ), 1.0f );

    const float body_width = doc.bounds( body ).width();
    const float jp_width = doc.bounds( jp ).width();
    CHECK( body_width != doctest::Approx( jp_width ) );
    CHECK( doc.bounds( quoted ).width() == doctest::Approx( jp_width ) );
    CHECK( doc.bounds( mixed ).width() == doctest::Approx( body_width + jp_width ).epsilon( 0.01 ) );   // 半分ずつ別の系統
    CHECK( doc.bounds( twice ).width() == doctest::Approx( body_width * 2.0f ).epsilon( 0.01 ) );

    const rich_text tagged = parse_rich_text( "<font=title>x</font><font=>" );
    REQUIRE( !tagged.spans.empty() );
    CHECK( tagged.spans[ 0 ].format.family == "title" );
    CHECK( tagged.errors == 1 );   // 名前の無い <font=>
}

TEST_CASE( "font_library: fonts( family, language ) はその言語を今の言語とみなした並び。空なら今の言語" )
{
    const font latin = small_font();
    const font jp = small_font();
    const font sc = small_font();
    const font kr = small_font();
    font_library fonts;
    fonts.add( "body", latin );
    fonts.add( "body", jp, { "ja" } );
    fonts.add( "body", sc, { "zh-Hans", "zh" } );
    fonts.set_language( "ja" );

    CHECK( list( fonts.fonts( "body", "zh-Hans" ) ) == std::vector<const font*>{ &sc, &latin, &jp } );
    CHECK( list( fonts.fonts( "body", "zh-CN" ) ) == std::vector<const font*>{ &sc, &latin, &jp } );   // zh-cn → zh
    CHECK( list( fonts.fonts( "body", "" ) ) == list( fonts.fonts( "body" ) ) );
    CHECK( list( fonts.fonts( "nope", "zh-Hans" ) ) == std::vector<const font*>{ &sc, &latin, &jp } );   // 知らない系統は既定の系統
    fonts.add( "body", kr, { "ko" } );   // 足すと言語ごとの並びも作り直す
    CHECK( list( fonts.fonts( "body", "ko" ) ) == std::vector<const font*>{ &kr, &latin, &jp, &sc } );
    CHECK( list( fonts.fonts( "body", "zh-Hans" ) ) == std::vector<const font*>{ &sc, &latin, &jp, &kr } );
}

TEST_CASE( "font_library: 要素の言語(set_language・lang)は子孫の文字が受け継ぎ、変える・動かすと並べ直す" )
{
    const font abc = small_font();
    auto noto = font::from_font_file( read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" ) );
    REQUIRE( noto.has_value() );

    text_system text;
    font_library fonts;
    fonts.add( "body", abc, { "en" } );
    fonts.add( "body", noto.value(), { "ja" } );
    fonts.set_language( "en" );
    document doc( text );
    doc.edit_layout( doc.root() ).align_items = align::start;
    doc.set_fonts( fonts );
    const node plain = doc.create_text( doc.root(), "abc", { .size = 40.0f, .wrap = false } );
    const node outer = doc.create( doc.root() );
    const node inner = doc.create( outer );
    const node label = doc.create_text( inner, "abc", { .size = 40.0f, .wrap = false } );
    doc.update( glm::vec2( 1000.0f ), 1.0f );
    const float english_width = doc.bounds( plain ).width();
    CHECK( doc.bounds( label ).width() == doctest::Approx( english_width ) );
    CHECK( doc.effective_language( label ).empty() );

    doc.set_language( outer, "ja-JP" );   // 先祖の言語を受け継ぐ
    doc.update( glm::vec2( 1000.0f ), 1.0f );
    const float japanese_width = doc.bounds( label ).width();
    CHECK( japanese_width != doctest::Approx( english_width ) );
    CHECK( doc.effective_language( label ) == "ja-JP" );
    CHECK( doc.language( outer ) == "ja-JP" );
    CHECK( doc.language( label ).empty() );
    CHECK( doc.bounds( plain ).width() == doctest::Approx( english_width ) );   // ほかの要素は今の言語のまま

    doc.set_language( inner, "en" );   // 一番近い先祖のもの
    doc.update( glm::vec2( 1000.0f ), 1.0f );
    CHECK( doc.bounds( label ).width() == doctest::Approx( english_width ) );
    doc.set_language( inner, "" );
    doc.update( glm::vec2( 1000.0f ), 1.0f );
    CHECK( doc.bounds( label ).width() == doctest::Approx( japanese_width ) );

    doc.move( inner, doc.root() );   // 言語の無い所へ動かすと今の言語に戻る
    doc.update( glm::vec2( 1000.0f ), 1.0f );
    CHECK( doc.bounds( label ).width() == doctest::Approx( english_width ) );
    doc.move( plain, outer );   // 言語のある所へ
    doc.update( glm::vec2( 1000.0f ), 1.0f );
    CHECK( doc.bounds( plain ).width() == doctest::Approx( japanese_width ) );

    // .nui の lang 属性
    const markup_parse_result parsed = parse_markup( R"(<box lang="ja"><text id="t">abc</text></box>)" );
    CHECK( parsed.errors == 0 );
    const markup_instance made = parsed.markup.instantiate( doc, doc.root() );
    doc.edit_layout( made.root() ).align_items = align::start;
    doc.set_text_content( made.find( "t" ), { .size = 40.0f, .wrap = false } );
    doc.update( glm::vec2( 1000.0f ), 1.0f );
    CHECK( doc.language( made.root() ) == "ja" );
    CHECK( doc.bounds( made.find( "t" ) ).width() == doctest::Approx( japanese_width ) );
}

TEST_CASE( "font_library: 既定でない系統は最後に既定の系統のフォント(無い字の頼り)。add_from はコピー、clear は空に" )
{
    const font a = small_font();
    const font b = small_font();
    const font c = small_font();
    font_library fonts;
    fonts.add( "body", a );
    fonts.add( "title", b );
    CHECK( list( fonts.fonts( "title" ) ) == std::vector<const font*>{ &b, &a } );
    fonts.add( "body", c );   // 既定の系統に足すと、ほかの系統の頼りも増える
    CHECK( list( fonts.fonts( "title" ) ) == std::vector<const font*>{ &b, &a, &c } );
    CHECK( list( fonts.fonts( "title", "ja" ) ) == std::vector<const font*>{ &b, &a, &c } );
    CHECK( list( fonts.fonts( "body" ) ) == std::vector<const font*>{ &a, &c } );

    font_library copy;
    copy.add_from( fonts );
    CHECK( copy.default_family() == "body" );
    CHECK( list( copy.fonts( "title" ) ) == std::vector<const font*>{ &b, &a, &c } );
    const u64 before = copy.version();
    copy.clear();
    CHECK( copy.fonts().empty() );
    CHECK( copy.version() > before );
}

TEST_CASE( "スタイルシートの @font-face: 系統と src を読む。足りない・知らない項目は書き間違い。clear で消える" )
{
    style_sheet sheet;
    const style_parse_result r = parse_style_sheet( R"(@font-face { font-family: title; src: "fonts/Title.ttf"; }
@font-face { font-family: 'mono'; src: 'fonts/Mono.ttf' }
@font-face { font-family: x; }
@font-face { font-family: y; src: "a.ttf"; weight: bold; }
.a { font-family: title; }
)",
                                                    sheet, "faces.nss" );
    REQUIRE( sheet.font_faces().size() == 3 );
    CHECK( sheet.font_faces()[ 0 ] == font_face{ .family = "title", .source = "fonts/Title.ttf", .line = 1 } );
    CHECK( sheet.font_faces()[ 1 ].family == "mono" );
    CHECK( sheet.font_faces()[ 1 ].source == "fonts/Mono.ttf" );
    CHECK( sheet.font_faces()[ 2 ].family == "y" );
    CHECK( r.errors == 2 );   // x に src が無い、y に weight
    sheet.clear();
    CHECK( sheet.font_faces().empty() );
}

TEST_CASE( "app::ui_font_faces: @font-face のフォントを読み、base をコピーした系統に足す。base が変わればコピー直す。無いフォントはログだけ" )
{
    const auto jobs = job::scheduler::create( { .worker_threads = 1 } ).value();
    // .nfont(ne_cook と同じ並び)
    const std::vector<std::byte> source = read_file( std::filesystem::path( NE_TEST_HARFBUZZ_FONTS ) / "Inconsolata-Regular.abc.ttf" );
    const guid id{ 0, 7 };
    const asset::font_format::font_info info{ .face_index = 0, .weight = 0.0f, .reserved = {} };
    asset::chunk_file::writer writer;
    writer.add_value( asset::font_format::chunk_info, info );
    writer.add( asset::font_format::chunk_data, source );
    const std::vector<std::byte> file = writer.finish( asset::font_format::magic, asset::font_format::version, id );
    test::asset_folder folder;
    folder.add( id, "font", "title.nfont", file );
    folder.finish();
    const asset::asset_database database = asset::asset_database::load( folder.path() ).value();

    const font body = small_font();
    font_library base;
    base.add( "body", body );
    style_sheet sheet;
    (void)parse_style_sheet( "@font-face { font-family: title; src: \"test/title.nfont\"; }\n@font-face { font-family: gone; src: \"nope.ttf\"; }", sheet,
                             "faces.nss" );
    {
        app::ui_font_faces faces( database, *jobs, &base );
        faces.update();
        CHECK( faces.library().default_family() == "body" );
        const style_sheet* sheets[] = { &sheet };
        faces.request( sheets, "test.nui" );
        do
        {
            (void)faces.update();
            std::this_thread::yield();
        } while( faces.library().fonts( "title" ).size() < 2 );
        const std::span<const font* const> title = faces.library().fonts( "title" );
        CHECK( title[ 0 ]->id() == id );
        CHECK( title[ 1 ] == &body );   // 無い字は本文のフォント
        CHECK_FALSE( faces.library().contains( "gone" ) );
        CHECK_FALSE( faces.update() );

        const font more = small_font();
        base.add( "body", more );   // base が変わった: コピー直す
        CHECK( faces.update() );
        CHECK( faces.library().fonts( "title" ).size() == 3 );

        sheet.clear();   // @font-face を消した: 系統から外す
        faces.request( sheets, "test.nui" );
        CHECK( faces.update() );
        CHECK_FALSE( faces.library().contains( "title" ) );
    }
}
