// nss を CSS に寄せた第 2 段: 文字の項目の継承、em・rem・%、inherit / unset / initial、重ねる順(レイヤー・詳しさ・!important・
// 直接のスタイル)、受け継いだ値が変わったときの計算し直し(並べ直し・シェーピング・描画の使い回しに古い結果が残らない)

#include "ne/ui/document.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/font.h"
#include "ne/ui/font_library.h"
#include "ne/ui/markup.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/text.h"
#include "support/read_file.h"

#include <doctest/doctest.h>

#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>

using namespace ne;
using namespace ne::ui;

namespace
{
    const font& body_font()
    {
        static const font f = [] {
            auto r = font::from_font_file( ne::test::read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" ), { .weight = 400.0f } );
            REQUIRE_MESSAGE( r.has_value(), "tests/assets のフォントを読めません" );
            return std::move( r ).value();
        }();
        return f;
    }

    struct inherit_fixture
    {
        text_system text_engine;
        font_library fonts;
        document doc{ text_engine };
        style_sheet sheet;

        inherit_fixture()
        {
            fonts.add( "body", body_font() );
            fonts.add( "title", body_font() );
            doc.set_fonts( fonts );
            doc.edit_layout( doc.root() ).align_items = align::start;
            doc.set_style_sheet( &sheet );
        }

        void update() { doc.update( glm::vec2( 800.0f, 600.0f ), 1.0f ); }

        style_parse_result load( std::string_view nss )
        {
            sheet.clear();
            const style_parse_result r = parse_style_sheet( nss, sheet, "inherit.nss" );
            CHECK( r.errors == 0 );
            return r;
        }

        const text_content& settings( node n ) const
        {
            const text_content* t = doc.text_settings( n );
            REQUIRE( t );
            return *t;
        }
    };

    bool same_bytes( const auto& a, const auto& b )
    {
        return std::memcmp( &a, &b, sizeof( a ) ) == 0;
    }

    // 2 つの document が同じ命令を描く
    void check_same_paint( const document& a, const document& b )
    {
        draw_list la;
        a.paint( la );
        draw_list lb;
        b.paint( lb );
        REQUIRE( la.primitives().size() == lb.primitives().size() );
        for( std::size_t i = 0; i < la.primitives().size(); ++i )
        {
            CHECK_MESSAGE( same_bytes( la.primitives()[ i ], lb.primitives()[ i ] ), "primitive ", i );
        }
    }
}

// --- 1. 継承 ---

TEST_CASE_FIXTURE( inherit_fixture, "継承: 文字の項目は箱から何段下の文字の要素へも受け継ぎ、途中で書けばそこから下が変わる" )
{
    load( R"nss(
.panel { font-size: 20px; font-family: title; line-height: 1.5; text-align: center; white-space: nowrap; font-weight: 700;
         text-outline: 1px #000000; }
.mid { font-size: 12px; text-align: end; }
)nss" );
    const node panel = doc.create( doc.root(), "panel" );
    const node box = doc.create( panel );
    const node deep = doc.create_text( doc.create( box ), "深い" );
    const node mid = doc.create( panel, "mid" );
    const node under_mid = doc.create_text( mid, "途中" );
    update();

    const text_content& d = settings( deep );
    CHECK( d.size == 20.0f );
    CHECK( d.family == "title" );
    CHECK( d.line_height == 1.5f );
    CHECK( d.align == text_align::center );
    CHECK_FALSE( d.wrap );
    CHECK( d.weight == 700.0f );
    CHECK( d.style.outline_width == 1.0f );

    const text_content& m = settings( under_mid );
    CHECK( m.size == 12.0f );                  // 途中の箱が上書き
    CHECK( m.align == text_align::end );
    CHECK( m.family == "title" );              // 書いていない項目は panel から
    CHECK( m.line_height == 1.5f );
}

TEST_CASE_FIXTURE( inherit_fixture, "継承: 受け継がない項目(余白・背景・text-decoration)は子へ渡らない" )
{
    load( ".panel { padding: 8px; background: #ff0000; text-decoration: underline; color: #00ff00; }" );
    const node panel = doc.create( doc.root(), "panel" );
    const node child = doc.create( panel );
    const node label = doc.create_text( panel, "文字" );
    update();
    CHECK( doc.layout( child ).padding == edges{} );
    CHECK( doc.visual( child ).background.fill == color::transparent() );
    CHECK_FALSE( settings( label ).style.underline );
    CHECK_FALSE( doc.visual( label ).text_color.has_value() );   // 文字の色は描くときに先祖から
    CHECK( doc.visual( panel ).text_color == color::rgb( 0x00FF00 ) );
}

TEST_CASE_FIXTURE( inherit_fixture, "継承: C++ で既定と違う大きさを書いた文字は受け継ぐ値より強く(既定と同じなら受け継ぐ)、規則には負ける" )
{
    load( ".panel { font-size: 20px; } .label { font-size: 10px; }" );
    const node panel = doc.create( doc.root(), "panel" );
    const node own = doc.create_text( panel, "指定", { .size = 30.0f } );
    const node plain = doc.create_text( panel, "既定", { .size = 16.0f } );
    const node labeled = doc.create_text( panel, "規則", { .size = 30.0f } );
    doc.set_classes( labeled, "label" );
    update();
    CHECK( settings( own ).size == 30.0f );
    CHECK( settings( plain ).size == 20.0f );
    CHECK( settings( labeled ).size == 10.0f );   // C++ のスタイルは規則の下の始まりの値
}

// --- 2. em・rem・%・inherit / unset / initial ---

TEST_CASE_FIXTURE( inherit_fixture, "em: font-size では親の字の大きさ、ほかの項目では自分の字の大きさの倍。入れ子でも掛かる" )
{
    load( R"nss(
.panel { font-size: 20px; }
.mid { font-size: 1.5em; padding: 1em; gap: 0.5em; }
.inner { font-size: 0.5em; margin-left: 2em; }
.half { font-size: 50%; }
.lead { font-size: 20px; line-height: 30px; }
)nss" );
    const node panel = doc.create( doc.root(), "panel" );
    const node mid = doc.create( panel, "mid" );
    const node inner = doc.create( mid, "inner" );
    const node label = doc.create_text( inner, "em" );
    const node half = doc.create_text( panel, "50%" );
    const node lead = doc.create_text( panel, "行" );
    doc.set_classes( half, "half" );
    doc.set_classes( lead, "lead" );
    update();
    CHECK( doc.layout( mid ).padding.left == 30.0f );    // 自分の 1.5 × 20
    CHECK( doc.layout( mid ).gap.x == 15.0f );
    CHECK( doc.layout( inner ).margin.left == 30.0f );   // 自分の 0.5 × 30 = 15 の 2 倍
    CHECK( settings( label ).size == 15.0f );
    CHECK( settings( half ).size == 10.0f );
    CHECK( settings( lead ).line_height == 1.5f );       // 長さは字の大きさで割った倍率

    // 親の字の大きさを変えると、em で書いた子孫も計算し直す
    doc.add_class( panel, "mid" );   // panel 自身が 1.5em(16 × 1.5 = 24)
    update();
    CHECK( settings( label ).size == doctest::Approx( 24.0f * 1.5f * 0.5f ) );
    CHECK( doc.layout( mid ).padding.left == doctest::Approx( 36.0f ) );
}

TEST_CASE_FIXTURE( inherit_fixture, "rem: ルートの要素の字の大きさ(無ければ 16px)。ルートを変えると rem で書いた要素を計算し直す" )
{
    load( ".x { padding: 2rem; font-size: 0.5rem; }" );
    const node x = doc.create( doc.root(), "x" );
    const node label = doc.create_text( x, "rem" );
    update();
    CHECK( doc.layout( x ).padding.top == 32.0f );
    CHECK( settings( label ).size == 8.0f );

    style_patch root;
    CHECK( parse_style_declarations( "font-size: 10px", root ).empty() );
    doc.set_inline_style( doc.root(), root );
    update();
    CHECK( doc.layout( x ).padding.top == 20.0f );
    CHECK( settings( label ).size == 5.0f );
}

TEST_CASE_FIXTURE( inherit_fixture, "inherit / unset / initial: どの項目にも書け、受け継がない項目の inherit は親が変わると計算し直す" )
{
    load( R"nss(
.panel { padding: 7px; font-size: 20px; cursor: pointer; }
.panel.wide { padding: 11px; }
.copy { padding: inherit; background: inherit; }
.reset { font-size: initial; }
.unset-size { font-size: unset; padding: unset; }
.plain-color { color: inherit; }
)nss" );
    const node panel = doc.create( doc.root(), "panel" );
    const node copy = doc.create( panel, "copy" );
    const node reset = doc.create_text( panel, "initial" );
    const node unset = doc.create( panel, "unset-size panel" );   // .panel の padding と font-size を unset で戻す
    const node unset_label = doc.create_text( unset, "unset" );
    doc.set_classes( reset, "reset" );
    update();
    CHECK( doc.layout( copy ).padding.left == 7.0f );
    CHECK( settings( reset ).size == 16.0f );             // initial は既定の値(受け継がない)
    CHECK( doc.layout( unset ).padding.left == 0.0f );    // 受け継がない項目の unset は initial
    CHECK( settings( unset_label ).size == 20.0f );       // 受け継ぐ項目の unset は inherit

    doc.add_class( panel, "wide" );
    update();
    CHECK( doc.layout( copy ).padding.left == 11.0f );   // 親が変わったので計算し直した

    const node colored = doc.create( panel, "plain-color" );
    update();
    CHECK_FALSE( doc.visual( colored ).text_color.has_value() );   // 文字の色の inherit は「無し」(先祖の色を使う)
}

TEST_CASE( "inherit / unset / initial / em は知らせを出さずに読み、revert は対応していないと知らせる" )
{
    style_sheet sheet;
    const style_parse_result ok = parse_style_sheet(
        ".a { width: inherit; font-size: unset; padding: initial; margin: 1em 2em; font: bold 1.2em/1.4 body; line-height: 120%; }", sheet, "a.nss" );
    CHECK( ok.errors == 0 );
    const style_parse_result revert = parse_style_sheet( ".a { padding: revert; }", sheet, "a.nss" );
    CHECK( revert.unsupported == 1 );
}

// --- 3. 重ねる順 ---

TEST_CASE_FIXTURE( inherit_fixture, "重ねる順: レイヤーは詳しさより先(アプリの .a がウィジェットの .a.b に勝つ)、!important はレイヤーを逆にする" )
{
    style_sheet component;
    parse_style_sheet( ".a.b { background: #ff0000; padding: 3px; } .a { margin-left: 5px !important; }", component, "component.nss" );
    doc.add_style_sheet( component, style_layer::component );
    load( ".a { background: #0000ff; margin-left: 9px !important; } .b { padding: 4px; }" );
    const node n = doc.create( doc.root(), "a b" );
    update();
    CHECK( doc.visual( n ).background.fill == color::rgb( 0x0000FF ) );
    CHECK( doc.layout( n ).padding.left == 4.0f );
    CHECK( doc.layout( n ).margin.left == 5.0f );   // !important ではウィジェットのレイヤーが強い
    doc.remove_style_sheet( component );
}

TEST_CASE_FIXTURE( inherit_fixture, "重ねる順: C++ のスタイル < 規則 < style=\"\"(set_inline_style)< !important の規則 < style の !important" )
{
    load( R"nss(
.x { background: #ff0000; padding: 1px; margin-left: 1px !important; margin-top: 1px !important; }
.x:hover { background: #00ff00; }
)nss" );
    const markup_parse_result r = parse_markup( R"(<box class="x" style="padding: 6px; margin-left: 6px; margin-top: 6px !important"/>)", "inline.nui" );
    REQUIRE( r.errors == 0 );
    const node n = r.markup.instantiate( doc, doc.root() ).root();
    update();
    CHECK( doc.layout( n ).padding.left == 6.0f );    // style="" は規則より強い
    CHECK( doc.layout( n ).margin.left == 1.0f );     // !important の規則は style="" より強い
    CHECK( doc.layout( n ).margin.top == 6.0f );      // style="" の !important は一番強い

    // C++ のスタイルは規則の下: 規則が書いた項目は規則の値、書いていない項目は C++ の値
    doc.edit_visual( n ).background.fill = color::rgb( 0x123456 );
    doc.edit_visual( n ).opacity = 0.5f;
    doc.set_state( n, state_bit::hover, true );
    update();
    CHECK( doc.visual( n ).background.fill == color::rgb( 0x00FF00 ) );
    CHECK( doc.visual( n ).opacity == 0.5f );
    // 必ず勝たせたい値は set_inline_style()
    doc.set_inline_style( n, style_patch().background( color::rgb( 0x123456 ) ) );
    update();
    CHECK( doc.visual( n ).background.fill == color::rgb( 0x123456 ) );
}

// --- 4. 計算し直しと使い回し ---

TEST_CASE_FIXTURE( inherit_fixture, "受け継いだ値が変わると子孫の文字を並べ直し(シェーピングもし直す)、描く命令は初めから作ったものと同じ" )
{
    const std::string_view nss = R"nss(
.panel { flex-direction: column; font-size: 14px; color: #c0c0c0; }
.panel.big { font-size: 22px; font-family: title; }
.row { flex-direction: row; gap: 4px; }
)nss";
    load( nss );
    const auto build = [ & ]( document& d, bool big ) {
        const node panel = d.create( d.root(), big ? "panel big" : "panel" );
        for( int i = 0; i < 3; ++i )
        {
            const node row = d.create( panel, "row" );
            d.create_text( row, "行の名前 " + std::to_string( i ) );
        }
        return panel;
    };
    const node panel = build( doc, false );
    update();
    draw_list before;
    doc.paint( before );
    const node first_text = doc.first_child( doc.first_child( panel ) );
    const float width_before = doc.bounds( first_text ).width();
    const u64 shaped = text_engine.statistics().shapings;

    doc.add_class( panel, "big" );
    update();
    CHECK( settings( first_text ).size == 22.0f );
    CHECK( doc.bounds( first_text ).width() > width_before );   // 並べ直した
    CHECK( text_engine.statistics().shapings > shaped );         // 大きさが変わったのでシェーピングし直した

    // 同じ状態を初めから作った document と同じ命令(描画の使い回しに古い文字が残っていない)
    document fresh( text_engine );
    fresh.set_fonts( fonts );
    fresh.edit_layout( fresh.root() ).align_items = align::start;
    fresh.set_style_sheet( &sheet );
    build( fresh, true );
    fresh.update( glm::vec2( 800.0f, 600.0f ), 1.0f );
    check_same_paint( doc, fresh );

    // 戻すと元の命令に戻る
    doc.remove_class( panel, "big" );
    update();
    draw_list after;
    doc.paint( after );
    REQUIRE( after.primitives().size() == before.primitives().size() );
    for( std::size_t i = 0; i < after.primitives().size(); ++i )
    {
        CHECK( same_bytes( after.primitives()[ i ], before.primitives()[ i ] ) );
    }
}

TEST_CASE_FIXTURE( inherit_fixture, "受け継ぐ値: 文字の要素を別の親へ動かす・親の style を変えると計算し直す" )
{
    load( ".a { font-size: 12px; } .b { font-size: 24px; }" );
    const node a = doc.create( doc.root(), "a" );
    const node b = doc.create( doc.root(), "b" );
    const node label = doc.create_text( a, "動く" );
    update();
    CHECK( settings( label ).size == 12.0f );
    doc.move( label, b );
    update();
    CHECK( settings( label ).size == 24.0f );

    style_patch inline_size;
    CHECK( parse_style_declarations( "font-size: 30px", inline_size ).empty() );
    doc.set_inline_style( b, inline_size );
    update();
    CHECK( settings( label ).size == 30.0f );
    doc.set_inline_style( b, style_patch{} );
    update();
    CHECK( settings( label ).size == 24.0f );
}
