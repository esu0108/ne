// nss を CSS に寄せた書き方: CSS で書ける書き方を CSS と同じ意味で読むこと、対応していない物を書き間違いと分けて知らせること。
// 枠線の省略形、position の relative・両側の伸び・inset、理由付きの知らせ、transition の順不同、省略形と別名、色、
// box-shadow とグラデーション、!important・initial・rem・:not()・:enabled・@font-face の url()・セレクターの並び、
// 子の並びの順番(:nth-child() など)、:focus-within

#include "ne/core/log.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/style_sheet.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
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

    struct css_fixture
    {
        text_system text_engine;
        document doc{ text_engine };
        style_sheet sheet;

        css_fixture()
        {
            doc.edit_layout( doc.root() ).align_items = align::start;
            doc.set_style_sheet( &sheet );
        }

        void update() { doc.update( glm::vec2( 1000.0f ), 1.0f ); }

        // シートを入れ替えて読む
        style_parse_result load( std::string_view nss )
        {
            sheet.clear();
            return parse_style_sheet( nss, sheet, "css.nss" );
        }

        // 1 つの規則 .x { declarations } を当てた要素のスタイル
        node styled( std::string_view declarations )
        {
            const node n = doc.create( doc.root(), "x" );
            last = load( std::string( ".x { " ) + std::string( declarations ) + " }" );
            update();
            return n;
        }

        style_parse_result last;
    };

    bool mentions( const style_parse_result& r, std::string_view word )
    {
        return std::ranges::any_of( r.messages, [ & ]( const std::string& m ) { return m.find( word ) != std::string::npos; } );
    }

    // 1 つの宣言の知らせ(parse_style_declarations と同じ読み方)
    std::vector<std::string> declare( std::string_view declarations, style_patch& patch )
    {
        return parse_style_declarations( declarations, patch );
    }
}

// --- 1. 枠線 ---

TEST_CASE_FIXTURE( css_fixture, "枠線: border は 太さ・線の種類・色 を順不同で読み、solid は描く(CSS からそのままコピーできる)" )
{
    const node a = styled( "border-bottom: 1px solid #2a2e37;" );
    CHECK( last.messages.empty() );
    CHECK( doc.visual( a ).background.border.bottom == border_side{ 1.0f, color::rgb( 0x2a2e37 ) } );
    CHECK( doc.visual( a ).background.border.top.width == 0.0f );

    styled( "border: #fff 2px solid;" );
    CHECK( last.messages.empty() );
    const node b = styled( "border: solid 2px red;" );
    CHECK( last.messages.empty() );
    CHECK( doc.visual( b ).background.border == border_style::all( 2.0f, color::rgb( 0xff0000 ) ) );

    // 線の種類を省き太さを書いたら solid
    const node c = styled( "border: 1.5px rgba( 255, 0, 0, 0.5 );" );
    CHECK( last.messages.empty() );
    CHECK( doc.visual( c ).background.border == border_style::all( 1.5f, color{ 255, 0, 0, 128 } ) );
}

TEST_CASE_FIXTURE( css_fixture, "枠線: 0・none・hidden は太さ 0、太さを省くと medium(3px)、色だけなら描かない(CSS と同じ見た目)" )
{
    CHECK( doc.visual( styled( "border: 2px solid red; border: 0;" ) ).background.border.top.width == 0.0f );
    CHECK( last.messages.empty() );
    CHECK( doc.visual( styled( "border: 2px solid red; border: none;" ) ).background.border.left.width == 0.0f );
    CHECK( doc.visual( styled( "border: 2px solid red; border-top: hidden;" ) ).background.border.top.width == 0.0f );
    CHECK( doc.visual( styled( "border: solid red;" ) ).background.border == border_style::all( 3.0f, color::rgb( 0xff0000 ) ) );
    CHECK( doc.visual( styled( "border: red;" ) ).background.border == border_style::all( 0.0f, color::rgb( 0xff0000 ) ) );
    const node t = styled( "border-width: thin medium thick 0;" );
    CHECK( last.messages.empty() );
    const border_style& w = doc.visual( t ).background.border;
    CHECK( w.top.width == 1.0f );
    CHECK( w.right.width == 3.0f );
    CHECK( w.bottom.width == 5.0f );
    CHECK( w.left.width == 0.0f );
}

TEST_CASE_FIXTURE( css_fixture, "枠線: border-style は none の辺を太さ 0 にし、破線などは solid で描いて対応していないと知らせる" )
{
    const node a = styled( "border: 2px solid red; border-style: solid none;" );
    CHECK( last.messages.empty() );
    const border_style& b = doc.visual( a ).background.border;
    CHECK( b.top.width == 2.0f );
    CHECK( b.right.width == 0.0f );
    CHECK( b.bottom.width == 2.0f );
    CHECK( b.left.width == 0.0f );
    CHECK( doc.visual( styled( "border: 2px solid red; border-left-style: none;" ) ).background.border.left.width == 0.0f );

    const node dashed = styled( "border: 1px dashed red;" );
    CHECK( doc.visual( dashed ).background.border == border_style::all( 1.0f, color::rgb( 0xff0000 ) ) );   // solid で描く
    CHECK( last.unsupported == 1 );
    CHECK( mentions( last, "dashed" ) );
    CHECK( is_unsupported_message( last.messages[ 0 ] ) );

    styled( "border-style: dotted;" );
    CHECK( last.unsupported == 1 );
}

TEST_CASE_FIXTURE( css_fixture, "枠線: 色を省くと色は変えず、currentColor が無いと知らせる。並びの誤りは書き間違い" )
{
    const node a = doc.create( doc.root(), "x y" );
    last = load( ".x { border: 1px solid #00ff00; } .x.y { border: 2px solid; }" );
    update();
    CHECK( doc.visual( a ).background.border == border_style::all( 2.0f, color::rgb( 0x00ff00 ) ) );
    CHECK( last.unsupported == 1 );
    CHECK( mentions( last, "currentColor" ) );

    styled( "border: 1px solid red blue;" );
    CHECK( last.errors == 1 );
    CHECK( last.unsupported == 0 );
}

// --- 2. position ---

TEST_CASE_FIXTURE( css_fixture, "position: relative は並べた位置から left / top だけずらし、兄弟の位置は変えない。right / bottom は逆へ" )
{
    const node row = doc.create( doc.root(), sized( 300, 100 ) );
    const node first = doc.create( row, sized( 50, 20 ) );
    const node middle = doc.create( row, "m", sized( 50, 20 ) );
    const node last_child = doc.create( row, sized( 50, 20 ) );
    load( ".m { position: relative; left: 10px; top: 5px; }" );
    update();
    CHECK( doc.bounds( first ).min.x == 0.0f );
    CHECK( doc.bounds( middle ).min == glm::vec2( 60.0f, 5.0f ) );
    CHECK( doc.bounds( last_child ).min.x == 100.0f );   // 並びは変わらない

    load( ".m { position: relative; right: 4px; bottom: 3px; }" );
    update();
    CHECK( doc.bounds( middle ).min == glm::vec2( 46.0f, -3.0f ) );

    load( ".m { position: relative; left: 7px; right: 100px; }" );   // 両方なら left が勝つ
    update();
    CHECK( doc.bounds( middle ).min.x == 57.0f );

    // static(既定)では left などは効かない
    load( ".m { position: static; left: 10px; top: 5px; }" );
    update();
    CHECK( doc.bounds( middle ).min == glm::vec2( 50.0f, 0.0f ) );
    load( ".m { left: 10px; }" );
    update();
    CHECK( doc.bounds( middle ).min.x == 50.0f );
    CHECK( doc.layout( middle ).position == position::normal );
}

TEST_CASE_FIXTURE( css_fixture, "position: relative はグリッドのセルに置いた位置からもずらす" )
{
    const node grid_box = doc.create( doc.root(), sized( 200, 100 ) );
    doc.edit_layout( grid_box ).display = display::grid;
    doc.edit_layout( grid_box ).grid_columns = grid_template( { grid_track::of( grid_size::px( 100 ) ), grid_track::of( grid_size::px( 100 ) ) } );
    doc.create( grid_box, sized( 10, 10 ) );
    const node second = doc.create( grid_box, "m", sized( 10, 10 ) );
    load( ".m { position: relative; top: 8px; left: -2px; }" );
    update();
    CHECK( doc.bounds( second ).min == glm::vec2( 98.0f, 8.0f ) );
}

TEST_CASE_FIXTURE( css_fixture, "position: absolute で左右(上下)の両方を書き大きさが auto なら伸ばす。inset は 1〜4 個" )
{
    const node parent = doc.create( doc.root(), sized( 300, 200 ) );
    doc.edit_layout( parent ).padding = edges::all( 10 );
    const node cover = doc.create( parent, "cover" );
    load( ".cover { position: absolute; inset: 0; }" );
    update();
    CHECK( doc.bounds( cover ).min == glm::vec2( 0.0f, 0.0f ) );   // 親の padding box(枠線の内側)
    CHECK( doc.bounds( cover ).size() == glm::vec2( 300.0f, 200.0f ) );

    load( ".cover { position: absolute; left: 10px; right: 20px; top: 5px; bottom: 15px; }" );
    update();
    CHECK( doc.bounds( cover ).min == glm::vec2( 10.0f, 5.0f ) );
    CHECK( doc.bounds( cover ).size() == glm::vec2( 270.0f, 180.0f ) );

    load( ".cover { position: absolute; inset: 10px 20px; }" );   // 上下 10・左右 20
    update();
    CHECK( doc.bounds( cover ).min == glm::vec2( 20.0f, 10.0f ) );
    CHECK( doc.bounds( cover ).size() == glm::vec2( 260.0f, 180.0f ) );

    // 大きさが決まっていれば left / top が勝つ
    load( ".cover { position: absolute; left: 10px; right: 20px; width: 50px; height: 30px; bottom: 4px; }" );
    update();
    CHECK( doc.bounds( cover ).min == glm::vec2( 10.0f, 166.0f ) );   // 上は auto なので下を基準
    CHECK( doc.bounds( cover ).size() == glm::vec2( 50.0f, 30.0f ) );

    // auto で書かなかったことにする
    load( ".cover { position: absolute; width: 50px; height: 30px; inset: 0; left: auto; top: auto; }" );
    update();
    CHECK( doc.bounds( cover ).min == glm::vec2( 250.0f, 170.0f ) );
    CHECK( doc.layout( cover ).inset_specified == edge_flags{ false, false, true, true } );
}

// --- 3. 理由付きの知らせ ---

TEST_CASE_FIXTURE( css_fixture, "知らせ: CSS では書けるが nss では対応していない物は理由を付けて、書き間違いと分けて知らせる" )
{
    const auto check_unsupported = [ & ]( std::string_view nss, std::string_view word ) {
        CAPTURE( nss );
        const style_parse_result r = load( nss );
        CHECK( r.unsupported == 1 );
        CHECK( r.errors == 1 );
        CHECK( mentions( r, word ) );
        CHECK( mentions( r, unsupported_prefix ) );
    };
    check_unsupported( ".a { padding: 1.5ex; }", "ex" );
    check_unsupported( ".a { width: 50dvw; }", "dvw" );
    check_unsupported( "@keyframes k { from { translate: 50vw 0; } }", "画面の大きさ" );
    check_unsupported( ".a { margin: 10%; }", "%" );
    check_unsupported( ".a { padding: revert; }", "revert" );
    check_unsupported( ".a { display: block; }", "flex か grid" );
    check_unsupported( ".a { position: fixed; }", "fixed" );
    check_unsupported( ".a { width: calc( 100% -4px ); }", "calc" );        // 符号の後に空白が無い
    check_unsupported( ".a { width: min( 50%, 100% - 20px ); }", "min" );    // 割合を含むものどうし
    check_unsupported( ".a { left: min( 50%, 20px ); }", "min" );
    check_unsupported( ".a { padding: calc( 10% + 2px ); }", "calc" );
    check_unsupported( ".a { width: round( 10px, 3px ); }", "round" );
    check_unsupported( ".a { min-width: max-content; }", "max-content" );
    check_unsupported( ".a { color: currentColor; }", "currentColor" );
    check_unsupported( ".a { word-spacing: 2px; }", "word-spacing" );
    check_unsupported( ".a { --gap: 4px; }", "$名前" );
    check_unsupported( ".a::before { opacity: 1; }", "::before" );
    check_unsupported( ".a:first-of-type { opacity: 1; }", ":first-of-type" );
    check_unsupported( "div { opacity: 1; }", "型セレクター" );
    check_unsupported( "#main { opacity: 1; }", "#id" );
    check_unsupported( ".a + .b { opacity: 1; }", "+" );
    check_unsupported( ".a[data-x] { opacity: 1; }", "属性" );
    check_unsupported( "@media ( max-width: 100px ) { .a { opacity: 1; } }", "@media" );
    check_unsupported( ".a { transform: skewX( 10deg ); }", "skewX" );

    // 書き間違いは知らせる
    const style_parse_result typo = load( ".a { colr: red; opacity: abc; } .b:hovr { opacity: 1; }" );
    CHECK( typo.errors == 3 );
    CHECK( typo.unsupported == 0 );
}

TEST_CASE_FIXTURE( css_fixture, "文字の項目を文字でない要素に書いても知らせず、子孫の文字の要素へ受け継ぐ(CSS と同じ)" )
{
    std::vector<std::string> warnings;
    const log_subscription listen( [ & ]( log_level level, std::string_view message ) {
        if( level == log_level::warning )
        {
            warnings.emplace_back( message );
        }
    } );
    load( ".panel { font-size: 20px; background: #102030; }\n.label { font-size: 14px; }" );
    const node panel = doc.create( doc.root(), "panel big" );
    const node label = doc.create_text( panel, "x" );
    const node plain = doc.create_text( panel, "y" );
    doc.add_class( label, "label" );
    update();
    CHECK( warnings.empty() );
    CHECK( doc.text_settings( label )->size == 14.0f );
    CHECK( doc.text_settings( plain )->size == 20.0f );
}

// --- 4. transition ---

TEST_CASE_FIXTURE( css_fixture, "transition: 順不同、時間は 1 つ目が長さ・2 つ目が遅れ、項目を省くと all" )
{
    load( ".a { transition: 0.2s; } .b { transition: 150ms opacity ease-in 50ms; } .c { transition: ease-out background 1s, 2s 0.5s; }" );
    const auto transitions_of = [ & ]( u32 rule ) { return sheet.at( rule ).patch.transitions(); };
    REQUIRE( transitions_of( 0 ).size() == 1 );
    CHECK( transitions_of( 0 )[ 0 ].property == style_property::count );
    CHECK( transitions_of( 0 )[ 0 ].duration == doctest::Approx( 0.2f ) );
    REQUIRE( transitions_of( 1 ).size() == 1 );
    CHECK( transitions_of( 1 )[ 0 ].property == style_property::opacity );
    CHECK( transitions_of( 1 )[ 0 ].duration == doctest::Approx( 0.15f ) );
    CHECK( transitions_of( 1 )[ 0 ].delay == doctest::Approx( 0.05f ) );
    CHECK( transitions_of( 1 )[ 0 ].curve == easing::ease_in() );
    REQUIRE( transitions_of( 2 ).size() == 2 );
    CHECK( transitions_of( 2 )[ 0 ].property == style_property::background );
    CHECK( transitions_of( 2 )[ 0 ].curve == easing::ease_out() );
    CHECK( transitions_of( 2 )[ 1 ].property == style_property::count );
    CHECK( transitions_of( 2 )[ 1 ].delay == doctest::Approx( 0.5f ) );
}

TEST_CASE_FIXTURE( css_fixture, "transition: 動かせない・知らない項目の組はその組だけ捨て、残りを使う(CSS と同じ)" )
{
    style_parse_result r = load( ".a { transition: font-size 0.2s, opacity 0.3s; }" );
    REQUIRE( sheet.at( 0 ).patch.transitions().size() == 1 );
    CHECK( sheet.at( 0 ).patch.transitions()[ 0 ].property == style_property::opacity );
    CHECK( r.unsupported == 1 );
    CHECK( mentions( r, "font-size のトランジション" ) );

    r = load( ".a { transition: opacty 1s, transform 1s; }" );
    REQUIRE( sheet.at( 0 ).patch.transitions().size() == 1 );
    CHECK( sheet.at( 0 ).patch.transitions()[ 0 ].property == style_property::transform );
    CHECK( r.errors == 1 );
    CHECK( r.unsupported == 0 );   // 書き間違い

    r = load( ".a { transition: opacity 1s steps( 4 ), color 1s; }" );
    REQUIRE( sheet.at( 0 ).patch.transitions().size() == 1 );
    CHECK( r.unsupported == 1 );

    r = load( ".a { transition: opacity 1s 2s 3s; }" );   // 時間が 3 つは書き間違い(宣言ごと捨てる)
    CHECK( r.errors == 1 );
    CHECK_FALSE( sheet.at( 0 ).patch.has_transitions() );
}

// --- 5. 省略形と別名 ---

TEST_CASE_FIXTURE( css_fixture, "flex: none / auto / 数 1〜3 個 / 基準だけ(CSS の省略形。数 1 つなら基準は 0)" )
{
    struct expect
    {
        std::string_view value;
        float grow;
        float shrink;
        length basis;
    };
    const expect cases[] = {
        { "1", 1, 1, length::px( 0 ) },          { "none", 0, 0, length::automatic() }, { "auto", 1, 1, length::automatic() },
        { "2 3", 2, 3, length::px( 0 ) },        { "2 3 10px", 2, 3, length::px( 10 ) }, { "0 0 0", 0, 0, length::px( 0 ) },
        { "30%", 1, 1, length::percent( 30 ) }, { "1 120px", 1, 1, length::px( 120 ) }, { "initial", 0, 1, length::automatic() },
    };
    for( const expect& e : cases )
    {
        CAPTURE( e.value );
        const node n = styled( std::string( "flex: " ) + std::string( e.value ) + ";" );
        CHECK( last.messages.empty() );
        CHECK( doc.layout( n ).flex_grow == e.grow );
        CHECK( doc.layout( n ).flex_shrink == e.shrink );
        CHECK( doc.layout( n ).flex_basis == e.basis );
    }
    styled( "flex: 1 10px 2;" );
    CHECK( last.errors == 1 );
}

TEST_CASE_FIXTURE( css_fixture, "省略形: flex-flow、row-gap / column-gap(別の規則でも混ざる)、place-*" )
{
    const node a = doc.create( doc.root(), "x y" );
    const style_parse_result r = load( R"nss(
        .x { flex-flow: wrap column; column-gap: 8px; place-items: center end; place-content: space-between center; place-self: end; }
        .x.y { row-gap: 3px; }
    )nss" );
    CHECK( r.messages.empty() );
    update();
    const layout_style& l = doc.layout( a );
    CHECK( l.direction == flex_direction::column );
    CHECK( l.wrap == flex_wrap::wrap );
    CHECK( l.gap == glm::vec2( 8.0f, 3.0f ) );
    CHECK( l.align_items == align::center );
    CHECK( l.justify_items == align::end );
    CHECK( l.align_content == justify::space_between );
    CHECK( l.justify_content == justify::center );
    CHECK( l.align_self == align::end );
    CHECK( l.justify_self == align::end );
}

TEST_CASE_FIXTURE( css_fixture, "font: [太さ] 大きさ[/行の高さ] 系統。省いた項目は既定に戻し、斜体などは対応していないと知らせる" )
{
    const node t = doc.create_text( doc.root(), "x" );
    doc.add_class( t, "x" );
    load( ".x { font: bold 14px/1.5 \"Noto Sans\", sans-serif; }" );
    update();
    const text_content* c = doc.text_settings( t );
    CHECK( c->size == 14.0f );
    CHECK( c->weight == 700.0f );
    CHECK( c->line_height == 1.5f );
    CHECK( c->family == "Noto Sans" );

    const style_parse_result r = load( ".x { line-height: 2; font-weight: 300; font: small-caps 1rem title; }" );
    update();
    c = doc.text_settings( t );
    CHECK( c->size == 16.0f );
    CHECK( c->weight == text_content{}.weight );
    CHECK( c->line_height == text_content{}.line_height );
    CHECK( c->family == "title" );
    CHECK( r.unsupported == 1 );
    CHECK( mentions( r, "small-caps" ) );

    CHECK( load( ".x { font: small serif; }" ).unsupported == 1 );
}

TEST_CASE_FIXTURE( css_fixture, "別名: max-width: none、overflow: auto、box-sizing: border-box、opacity の割合、line-height: normal" )
{
    const node a = styled( "max-width: 100px; max-width: none; max-height: none; overflow: auto; box-sizing: border-box; opacity: 40%;" );
    CHECK( last.messages.empty() );
    CHECK( doc.layout( a ).max_width.is_auto() );
    CHECK( doc.layout( a ).max_height.is_auto() );
    CHECK( doc.layout( a ).overflow == overflow::scroll );
    CHECK( doc.visual( a ).opacity == doctest::Approx( 0.4f ) );

    styled( "box-sizing: content-box;" );
    CHECK( last.unsupported == 1 );
    CHECK( mentions( last, "content-box" ) );
}

TEST_CASE_FIXTURE( css_fixture, "visibility: hidden は場所を取るが描かず選ばれない。子は visible で見える(CSS と同じく受け継ぐ)" )
{
    const node box = doc.create( doc.root(), "hide", sized( 100, 100 ) );
    const node child = doc.create( box, "show", sized( 40, 40 ) );
    const node grandchild = doc.create( box, sized( 30, 30 ) );
    const node after = doc.create( doc.root(), sized( 10, 10 ) );
    load( ".hide { visibility: hidden; background: #f00; } .show { visibility: visible; background: #00f; }" );
    update();
    CHECK( doc.bounds( after ).min.y == 100.0f );   // 場所は取る(ルートは縦に並べる)
    CHECK_FALSE( doc.visible( box ) );
    CHECK( doc.visible( child ) );
    CHECK_FALSE( doc.visible( grandchild ) );   // 受け継ぐ
    CHECK( doc.hit_test( glm::vec2( 20.0f, 20.0f ) ) == child );
    CHECK_FALSE( doc.hit_test( glm::vec2( 60.0f, 20.0f ) ).valid() );   // 見えない box と孫は選ばれない

    draw_list hidden;
    doc.paint( hidden );
    load( ".hide { visibility: visible; background: #f00; } .show { visibility: visible; background: #00f; }" );
    update();
    draw_list shown;
    doc.paint( shown );
    CHECK( hidden.primitives().size() + 1 == shown.primitives().size() );   // 見えない box の背景だけ描かない
    CHECK( doc.hit_test( glm::vec2( 60.0f, 20.0f ) ) == grandchild );
}

TEST_CASE_FIXTURE( css_fixture, "translate / scale / rotate(個別の性質): transform と合わせて描く。none と既定に戻す" )
{
    const node a = styled( "transform: translateX( 5px ) scale( 2 ); translate: 10px 4px; scale: 1.5; rotate: 0.25turn;" );
    CHECK( last.messages.empty() );
    const transform_style shown = doc.visual( a ).shown_transform();
    CHECK( shown.translate == glm::vec2( 15.0f, 4.0f ) );
    CHECK( shown.scale == glm::vec2( 3.0f ) );
    CHECK( shown.rotate == doctest::Approx( 90.0f ) );
    CHECK( doc.visual( a ).transform.translate == glm::vec2( 5.0f, 0.0f ) );   // transform は別に持つ

    const node b = styled( "translate: 1px 2px 3px;" );
    CHECK( last.unsupported == 1 );
    CHECK( doc.visual( b ).individual_transform.identity() );
    styled( "rotate: x 10deg;" );
    CHECK( last.unsupported == 1 );

    // 個別の性質もトランジションで動かせる
    CHECK( load( ".a { transition: translate 1s, scale 1s, rotate 1s; }" ).messages.empty() );
    CHECK( sheet.at( 0 ).patch.transitions().size() == 3 );
}

// --- 6. 色 ---

TEST_CASE( "色: 名前の色・hsl()・rgb() の空白区切りと / の不透明度・割合・大文字小文字を区別しない・#rgba" )
{
    CHECK( parse_style_color( "red" ) == color::rgb( 0xff0000 ) );
    CHECK( parse_style_color( "RebeccaPurple" ) == color::rgb( 0x663399 ) );
    CHECK( parse_style_color( "lightgoldenrodyellow" ) == color::rgb( 0xfafad2 ) );
    CHECK( parse_style_color( "WHITE" ) == color::white() );
    CHECK( parse_style_color( "Transparent" ) == color::transparent() );
    CHECK( parse_style_color( "hsl( 120, 100%, 50% )" ) == color::rgb( 0x00ff00 ) );
    CHECK( parse_style_color( "hsl( 0 100% 50% / 50% )" ) == color{ 255, 0, 0, 128 } );
    CHECK( parse_style_color( "hsla( 240deg, 100%, 50%, 0.5 )" ) == color{ 0, 0, 255, 128 } );
    CHECK( parse_style_color( "hsl( 0.5turn 100% 25% )" ) == color::rgb( 0x008080 ) );
    CHECK( parse_style_color( "rgb( 255 0 0 / 0.5 )" ) == color{ 255, 0, 0, 128 } );
    CHECK( parse_style_color( "rgb(255 0 0/50%)" ) == color{ 255, 0, 0, 128 } );
    CHECK( parse_style_color( "rgb( 100%, 0%, 50% )" ) == color{ 255, 0, 128, 255 } );
    CHECK( parse_style_color( "RGB( 1, 2, 3 )" ) == color{ 1, 2, 3, 255 } );
    CHECK( parse_style_color( "rgba( 1, 2, 3 )" ) == color{ 1, 2, 3, 255 } );   // CSS Color 4 では rgb と rgba は同じ
    CHECK( parse_style_color( "rgb( 1, 2, 3, 0.5 )" ) == color{ 1, 2, 3, 128 } );
    CHECK( parse_style_color( "#F008" ) == color{ 255, 0, 0, 0x88 } );
    CHECK( parse_style_color( "#ABCDEF" ) == color::rgb( 0xabcdef ) );
    CHECK_FALSE( parse_style_color( "rgb( 1 2 )" ) );
    CHECK_FALSE( parse_style_color( "rgb( 1, 2 3 )" ) );
    CHECK_FALSE( parse_style_color( "reddish" ) );
    CHECK_FALSE( parse_style_color( "hsl( 1 2 3 4 )" ) );

    style_patch patch;
    CHECK( declare( "BACKGROUND: Red; Display: GRID; Cursor: Pointer", patch ).empty() );   // 項目の名前と言葉も
}

// --- 7. 影とグラデーション ---

TEST_CASE_FIXTURE( css_fixture, "box-shadow: ぼかしの省略・色を先に・inset・複数" )
{
    const node a = styled( "box-shadow: 0 2px #000;" );
    CHECK( last.messages.empty() );
    REQUIRE( doc.visual( a ).shadows.size() == 1 );
    CHECK( doc.visual( a ).shadows[ 0 ].offset == glm::vec2( 0.0f, 2.0f ) );
    CHECK( doc.visual( a ).shadows[ 0 ].blur == 0.0f );
    CHECK_FALSE( doc.visual( a ).shadows[ 0 ].inset );

    const node b = styled( "box-shadow: #ff0000 1px 2px 3px 4px;" );
    CHECK( last.messages.empty() );
    REQUIRE( doc.visual( b ).shadows.size() == 1 );
    CHECK( doc.visual( b ).shadows[ 0 ].shadow == color::rgb( 0xff0000 ) );
    CHECK( doc.visual( b ).shadows[ 0 ].spread == 4.0f );

    const node c = styled( "box-shadow: inset 0 1px red, 0 4px 8px rgba( 0, 0, 255, 0.5 ), 1px 2px blue inset;" );
    CHECK( last.messages.empty() );
    REQUIRE( doc.visual( c ).shadows.size() == 3 );
    CHECK( doc.visual( c ).shadows[ 0 ].inset );
    CHECK_FALSE( doc.visual( c ).shadows[ 1 ].inset );
    CHECK( doc.visual( c ).shadows[ 1 ].blur == 8.0f );
    CHECK( doc.visual( c ).shadows[ 2 ].inset );
    CHECK( doc.visual( c ).shadows[ 2 ].shadow == color::rgb( 0x0000ff ) );

    CHECK( doc.visual( styled( "box-shadow: 0 1px red; box-shadow: none;" ) ).shadows.empty() );
    styled( "box-shadow: 0 2px 4px;" );
    CHECK( last.unsupported == 1 );
    CHECK( mentions( last, "currentColor" ) );
    for( const char* wrong : { "0 2px 4px 1px 3px red", "0 red 2px", "0 2px -1px red", "inset inset 0 1px red", "0 1px red, none", "0 1px red," } )
    {
        CAPTURE( wrong );
        styled( std::string( "box-shadow: " ) + wrong + ";" );
        CHECK( last.unsupported == 0 );
        CHECK( last.errors == 1 );
    }
}

TEST_CASE_FIXTURE( css_fixture, "linear-gradient: to 辺・角度の単位・向きの省略(上から下)・色の位置" )
{
    const auto gradient = [ & ]( std::string_view value ) {
        const node n = styled( std::string( "background: " ) + std::string( value ) + ";" );
        CAPTURE( value );
        CHECK( last.messages.empty() );
        REQUIRE( doc.visual( n ).background.gradient );
        return *doc.visual( n ).background.gradient;
    };
    const auto angle_of = [ & ]( std::string_view value ) { return gradient( std::string( "linear-gradient( " ) + std::string( value ) + " )" ).angle; };
    CHECK( angle_of( "to right, red, blue" ) == doctest::Approx( 90.0f ) );
    CHECK( angle_of( "to top, red, blue" ) == doctest::Approx( 0.0f ) );
    CHECK( angle_of( "to bottom left, red, blue" ) == doctest::Approx( 225.0f ) );
    CHECK( angle_of( "0.25turn, red, blue" ) == doctest::Approx( 90.0f ) );
    CHECK( angle_of( "45deg, red, blue" ) == doctest::Approx( 45.0f ) );
    CHECK( angle_of( "red, blue" ) == doctest::Approx( 180.0f ) );
    CHECK( gradient( "linear-gradient( to bottom left, red, blue )" ).corner == glm::vec2( -1.0f, 1.0f ) );
    CHECK( gradient( "linear-gradient( to left, red, blue )" ).corner == glm::vec2( 0.0f ) );

    const gradient_style g = gradient( "repeating-linear-gradient( 45deg, red 0 10px, 25% blue, green 20px 50% )" );
    CHECK( g.repeating );
    REQUIRE( g.stops.size() == 5 );
    CHECK( g.stops[ 0 ].fill == color::rgb( 0xff0000 ) );
    CHECK( g.stops[ 0 ].position == offset_length( 0.0f ) );
    CHECK( g.stops[ 1 ].fill == color::rgb( 0xff0000 ) );
    CHECK( g.stops[ 1 ].position == offset_length( 10.0f ) );
    CHECK( g.stops[ 2 ].position == offset_length::percent( 25.0f ) );
    CHECK( g.stops[ 4 ].position == offset_length::percent( 50.0f ) );
    CHECK_FALSE( gradient( "linear-gradient( red, blue, green )" ).stops[ 1 ].position );

    const node cleared = styled( "background: red; background: none;" );
    CHECK( doc.visual( cleared ).background.fill == color::transparent() );
}

TEST_CASE_FIXTURE( css_fixture, "radial-gradient・conic-gradient: 形・大きさ・位置・始まりの向き。読めない書き方は知らせる" )
{
    using shape = gradient_style::shape;
    using extent = gradient_style::extent;
    const auto gradient = [ & ]( std::string_view value ) {
        const node n = styled( std::string( "background-image: " ) + std::string( value ) + ";" );
        CAPTURE( value );
        CHECK( last.messages.empty() );
        REQUIRE( doc.visual( n ).background.gradient );
        return *doc.visual( n ).background.gradient;
    };
    gradient_style g = gradient( "radial-gradient( red, blue )" );
    CHECK( g.kind == shape::radial );
    CHECK_FALSE( g.circle );
    CHECK( g.size == extent::farthest_corner );
    CHECK( g.center == offset_2d( offset_length::percent( 50.0f ), offset_length::percent( 50.0f ) ) );

    g = gradient( "radial-gradient( closest-side circle at left 20px, red, blue )" );
    CHECK( g.circle );
    CHECK( g.size == extent::closest_side );
    CHECK( g.center == offset_2d( offset_length::percent( 0.0f ), offset_length( 20.0f ) ) );

    g = gradient( "radial-gradient( 40px at top, red, blue )" );
    CHECK( g.circle );
    CHECK( g.size == extent::lengths );
    CHECK( g.radius.x == offset_length( 40.0f ) );
    CHECK( g.center.y == offset_length::percent( 0.0f ) );

    g = gradient( "radial-gradient( ellipse 40px 50%, red, blue )" );
    CHECK_FALSE( g.circle );
    CHECK( g.radius == offset_2d( offset_length( 40.0f ), offset_length::percent( 50.0f ) ) );

    g = gradient( "repeating-conic-gradient( from 90deg at 25% 75%, red 0deg 45deg, blue 25% )" );
    CHECK( g.kind == shape::conic );
    CHECK( g.repeating );
    CHECK( g.angle == doctest::Approx( 90.0f ) );
    CHECK( g.center.x == offset_length::percent( 25.0f ) );
    REQUIRE( g.stops.size() == 3 );
    CHECK( g.stops[ 1 ].position->ratio == doctest::Approx( 12.5f ) );
    CHECK( g.stops[ 2 ].position->ratio == doctest::Approx( 25.0f ) );
    CHECK( gradient( "conic-gradient( red, blue )" ).angle == 0.0f );

    for( const char* wrong : { "radial-gradient( red )", "radial-gradient( circle 10px 20px, red, blue )", "radial-gradient( 50%, red, blue )",
                               "radial-gradient( ellipse 10px, red, blue )", "radial-gradient( -5px, red, blue )", "conic-gradient( 90deg, red, blue )",
                               "conic-gradient( red 10px, blue )", "linear-gradient( to left right, red, blue )", "linear-gradient( to top top, red, blue )",
                               "linear-gradient( red 1px 2px 3px, blue )", "linear-gradient( 45deg )", "gradient( red, blue )" } )
    {
        CAPTURE( wrong );
        const node n = styled( std::string( "background: " ) + wrong + ";" );
        CHECK( last.errors + last.unsupported == 1 );
        CHECK_FALSE( doc.visual( n ).background.gradient );
    }
    styled( "background: linear-gradient( red, 30%, blue );" );
    CHECK( last.unsupported == 1 );
    styled( "background: linear-gradient( in oklab, red, blue );" );
    CHECK( last.unsupported == 1 );
}

// --- 8. !important・initial・rem・:not()・:enabled・@font-face・セレクターの並び ---

TEST_CASE_FIXTURE( css_fixture, "!important: 詳しさより先に勝ち、同じ規則の中でも後の普通の宣言に勝つ。@keyframes の中は使わない" )
{
    const node a = doc.create( doc.root(), "x y" );
    const style_parse_result r = load( R"nss(
        .x { opacity: 0.2 !important; padding: 1px ! important; }
        .x.y { opacity: 0.5; padding: 9px; }
        .y { color: red !important; color: blue; }
        @keyframes k { from { opacity: 0 !important; } }
    )nss" );
    CHECK( r.errors == 1 );   // @keyframes の中
    update();
    CHECK( doc.visual( a ).opacity == 0.2f );
    CHECK( doc.layout( a ).padding == edges::all( 1.0f ) );
    CHECK( doc.visual( a ).text_color == color::rgb( 0xff0000 ) );

    // 両方 !important なら詳しさの順
    load( ".x { opacity: 0.2 !important; } .x.y { opacity: 0.7 !important; }" );
    update();
    CHECK( doc.visual( a ).opacity == 0.7f );

    // トランジションも
    load( ".x { transition: opacity 1s !important; } .x.y { transition: none; }" );
    update();
    REQUIRE( sheet.at( 0 ).patch.transitions_important() );

    style_patch inline_style;
    CHECK( declare( "opacity: 0.5 !important", inline_style ).empty() );   // 直接のスタイルの !important は !important の規則より強い
    CHECK( inline_style.important_properties().contains( style_property::opacity ) );
}

TEST_CASE_FIXTURE( css_fixture, "initial はすべての項目で既定の値に戻し、色・カーソルの inherit / unset は先祖のものにする" )
{
    for( const style_property_info& info : style_properties() )
    {
        CAPTURE( info.name );
        CHECK( load( ".a { " + std::string( info.name ) + ": initial; }" ).messages.empty() );
    }
    const node a = doc.create( doc.root(), "x y" );
    load( ".x { padding: 4px; display: grid; color: red; transition: opacity 1s; border: 2px solid red; } "
          ".x.y { padding: initial; display: initial; color: inherit; transition: initial; border: initial; }" );
    update();
    CHECK( doc.layout( a ).padding == edges{} );
    CHECK( doc.layout( a ).display == display::flex );
    CHECK_FALSE( doc.visual( a ).text_color );
    CHECK( doc.visual( a ).background.border == border_style{} );
    CHECK( sheet.at( 1 ).patch.has_transitions() );
    CHECK( sheet.at( 1 ).patch.transitions().empty() );

    load( ".x { margin: 3px; cursor: pointer; } .x.y { margin: unset; cursor: unset; }" );
    update();
    CHECK( doc.layout( a ).margin == edges{} );
    CHECK_FALSE( doc.visual( a ).cursor );
}

TEST_CASE_FIXTURE( css_fixture, "rem はルートの要素に字の大きさが無ければ rem_pixels(16)倍の px" )
{
    CHECK( rem_pixels == text_content{}.size );
    const node a = styled( "padding: 1rem 0.5rem; width: 2.5REM;" );
    CHECK( last.messages.empty() );
    CHECK( doc.layout( a ).padding == edges{ 8, 16, 8, 16 } );
    CHECK( doc.layout( a ).width == length::px( 40 ) );
}

TEST_CASE_FIXTURE( css_fixture, ":not() と :enabled: 付いていないクラス・状態に合い、詳しさは 1。状態が変わると計算し直す" )
{
    const auto s = parse_selector( ".row:not( .selected, :hover ):enabled" );
    REQUIRE( s );
    CHECK( s->specificity == 3 );
    CHECK( s->parts[ 0 ].excluded_classes.size() == 1 );
    CHECK( s->parts[ 0 ].excluded_states == ( state_bit::hover | state_bit::disabled ) );
    CHECK( parse_selector( ":not( :enabled )" )->parts[ 0 ].states == state_bit::disabled );

    std::string error;
    CHECK_FALSE( parse_selector( ":not( .a.b )", &error ) );
    CHECK( is_unsupported_message( error ) );

    const node plain = doc.create( doc.root(), "row" );
    const node picked = doc.create( doc.root(), "row selected" );
    load( ".row:not( .selected ) { opacity: 0.5; } .row:enabled { padding: 2px; } .row:not( :hover ) { margin: 1px; }" );
    update();
    CHECK( doc.visual( plain ).opacity == 0.5f );
    CHECK( doc.visual( picked ).opacity == 1.0f );
    CHECK( doc.layout( plain ).padding == edges::all( 2.0f ) );
    CHECK( doc.layout( plain ).margin == edges::all( 1.0f ) );
    doc.set_state( plain, state_bit::disabled | state_bit::hover, true );
    update();
    CHECK( doc.layout( plain ).padding == edges{} );
    CHECK( doc.layout( plain ).margin == edges{} );
    doc.remove_class( picked, "selected" );
    update();
    CHECK( doc.visual( picked ).opacity == 0.5f );
}

TEST_CASE_FIXTURE( css_fixture, "セレクターの並びの 1 つでも読めなければ規則ごと捨てる(CSS と同じ)" )
{
    const node a = doc.create( doc.root(), "a" );
    const style_parse_result r = load( ".a, .b::before { opacity: 0.5; }\n.a, .c { padding: 3px; }" );
    update();
    CHECK( r.rules == 2 );
    CHECK( r.unsupported == 1 );
    CHECK( doc.visual( a ).opacity == 1.0f );
    CHECK( doc.layout( a ).padding == edges::all( 3.0f ) );
}

TEST_CASE_FIXTURE( css_fixture, "@font-face: src は url( … ) と format() も読む。並びは最初の 1 つ、太さなどは対応していないと知らせる" )
{
    style_parse_result r = load( "@font-face { font-family: title; src: url( \"fonts/Title.ttf\" ) format( \"truetype\" ); }" );
    CHECK( r.messages.empty() );
    REQUIRE( sheet.font_faces().size() == 1 );
    CHECK( sheet.font_faces()[ 0 ].source == "fonts/Title.ttf" );

    r = load( "@font-face { font-family: a; src: url(fonts/A.ttf), url(fonts/B.ttf); font-weight: 700; }" );
    CHECK( r.unsupported == 2 );
    REQUIRE( sheet.font_faces().size() == 1 );
    CHECK( sheet.font_faces()[ 0 ].source == "fonts/A.ttf" );
}

TEST_CASE_FIXTURE( css_fixture, "transition の名前: 動かせる項目はどれも宣言の名前で指せ、動かせない項目は指せない。省略形は書く項目すべて" )
{
    style_property_set reached;
    for( const style_property_info& info : style_properties() )
    {
        load( ".a { transition: " + std::string( info.name ) + " 1s; }" );
        if( sheet.size() != 0 )
        {
            for( const transition_spec& t : sheet.at( 0 ).patch.transitions() )
            {
                reached.insert( t.property );
            }
        }
    }
    for( u32 p = 0; p < style_property_count; ++p )
    {
        const auto property = static_cast<style_property>( p );
        CAPTURE( style_property_name( property ) );
        CHECK( reached.contains( property ) == is_animatable( property ) );
    }
    load( ".a { transition: border 1s; }" );
    CHECK( sheet.at( 0 ).patch.transitions().size() == 8 );   // 4 辺の太さと色
}

TEST_CASE_FIXTURE( css_fixture, "padding・margin・inset は辺ごとの項目を書く: !important も辺ごとに勝つ" )
{
    const node n = styled( "padding: 4px !important; padding-left: 20px; inset: 1px 2px !important; left: 9px;" );
    CHECK( last.messages.empty() );
    CHECK( doc.layout( n ).padding == edges::all( 4.0f ) );
    CHECK( doc.layout( n ).inset.left == offset_length( 2.0f ) );
}

TEST_CASE_FIXTURE( css_fixture, "割合を書ける項目では、ほかの書き間違いを「割合は対応していない」と知らせない" )
{
    CHECK_FALSE( mentions( load( ".a { font-size: 50% wrong; }" ), "の割合" ) );
    CHECK( mentions( load( ".a { padding: 10%; }" ), "の割合" ) );
}

// --- 子の並びの順番(:first-child・:nth-child() など) ---

namespace
{
    // parent の子のうち、不透明度が 0.5 になったもの("x--" の形。x が合った子)
    std::string matched_children( const document& doc, node parent )
    {
        std::string out;
        for( node c = doc.first_child( parent ); c.valid(); c = doc.next_sibling( c ) )
        {
            out += doc.visual( c ).opacity == 0.5f ? 'x' : '-';
        }
        return out;
    }
}

TEST_CASE_FIXTURE( css_fixture, "順番の条件: :first-child・:last-child・:only-child・:nth-child()・:nth-last-child() と :not()" )
{
    const node list = doc.create( doc.root(), "list" );
    for( int i = 0; i < 7; ++i )
    {
        doc.create( list, "row" );
    }
    const node single = doc.create( doc.root(), "list" );
    doc.create( single, "row" );
    const auto matched = [ & ]( std::string_view condition ) {
        CHECK( load( std::string( ".row" ) + std::string( condition ) + " { opacity: 0.5; }" ).messages.empty() );
        update();
        return matched_children( doc, list ) + " " + matched_children( doc, single );
    };
    CHECK( matched( ":first-child" ) == "x------ x" );
    CHECK( matched( ":last-child" ) == "------x x" );
    CHECK( matched( ":only-child" ) == "------- x" );
    CHECK( matched( ":nth-child( 3 )" ) == "--x---- -" );
    CHECK( matched( ":nth-child( odd )" ) == "x-x-x-x x" );
    CHECK( matched( ":nth-child(even)" ) == "-x-x-x- -" );
    CHECK( matched( ":nth-child( 3n + 1 )" ) == "x--x--x x" );
    CHECK( matched( ":nth-child( 3N-1 )" ) == "-x--x-- -" );
    CHECK( matched( ":nth-child( -n + 3 )" ) == "xxx---- x" );
    CHECK( matched( ":nth-child( n + 6 )" ) == "-----xx -" );
    CHECK( matched( ":nth-child( n )" ) == "xxxxxxx x" );
    CHECK( matched( ":nth-child( 0 )" ) == "------- -" );
    CHECK( matched( ":nth-last-child( 2 )" ) == "-----x- -" );
    CHECK( matched( ":not( :last-child )" ) == "xxxxxx- -" );
    CHECK( matched( ":not( :first-child, :nth-child( 2n ) )" ) == "--x-x-x -" );
    CHECK( matched( ":not( :only-child )" ) == "xxxxxxx -" );   // 最初の子でも、1 つだけでなければ合う
    CHECK( matched( ":nth-child( n + 2 ):nth-child( -n + 4 )" ) == "-xxx--- -" );

    CHECK( parse_selector( ".row:nth-child( 2n ):not( :first-child )" )->specificity == 3 );
    for( const char* bad : { ".row:nth-child { opacity: 1; }", ".row:nth-child() { opacity: 1; }", ".row:nth-child( 2x ) { opacity: 1; }",
                             ".row:nth-child( n2 ) { opacity: 1; }", ".row:nth-child( + ) { opacity: 1; }" } )
    {
        CAPTURE( bad );
        const style_parse_result r = load( bad );
        CHECK( r.errors == 1 );
        CHECK( r.unsupported == 0 );
    }
    CHECK( load( ".row:nth-child( 2 of .a ) { opacity: 1; }" ).unsupported == 1 );
}

TEST_CASE_FIXTURE( css_fixture, "順番の条件: 子を足す・消す・動かす・別の親へ移すと、同じ親の子が計算し直される。隠した子も数える" )
{
    const node list = doc.create( doc.root(), "list" );
    const node other = doc.create( doc.root(), "list" );
    load( ".row:nth-child( even ), .row:last-child { opacity: 0.5; } .row:first-child .label { opacity: 0.5; } .hidden { display: none; }" );
    std::vector<node> rows;
    for( int i = 0; i < 3; ++i )
    {
        rows.push_back( doc.create( list, "row" ) );
        doc.create( rows.back(), "label" );
    }
    const auto label = [ & ]( node row ) { return doc.visual( doc.first_child( row ) ).opacity; };
    update();
    CHECK( matched_children( doc, list ) == "-xx" );
    CHECK( label( rows[ 0 ] ) == 0.5f );
    CHECK( label( rows[ 1 ] ) == 1.0f );

    rows.push_back( doc.create( list, "row" ) );
    update();
    CHECK( matched_children( doc, list ) == "-x-x" );

    doc.move( rows[ 1 ], list, rows[ 0 ] );   // 先頭へ
    update();
    CHECK( matched_children( doc, list ) == "-x-x" );
    CHECK( doc.visual( rows[ 0 ] ).opacity == 0.5f );
    CHECK( label( rows[ 0 ] ) == 1.0f );   // 先祖の条件の順番
    CHECK( label( rows[ 1 ] ) == 0.5f );

    doc.add_class( rows[ 1 ], "hidden" );
    update();
    CHECK( doc.visual( rows[ 0 ] ).opacity == 0.5f );   // 隠しても番号は変わらない(CSS と同じ)

    doc.destroy( rows[ 1 ] );
    update();
    CHECK( matched_children( doc, list ) == "-xx" );
    CHECK( label( rows[ 0 ] ) == 0.5f );

    doc.move( rows[ 0 ], other );
    update();
    CHECK( matched_children( doc, list ) == "-x" );
    CHECK( matched_children( doc, other ) == "x" );

    // 並びの変わった親ごと消しても、使い回した番号の要素を取り違えない
    doc.create( list, "row" );
    doc.destroy( list );
    doc.create( doc.root(), "row" );
    update();
    CHECK( matched_children( doc, other ) == "x" );
}

TEST_CASE_FIXTURE( css_fixture, "順番の条件: 使わないシートでは子を足しても兄弟を計算し直さない" )
{
    const node list = doc.create( doc.root(), "list" );
    for( int i = 0; i < 1000; ++i )
    {
        doc.create( list, "row" );
    }
    load( ".row { opacity: 0.5; }" );
    update();
    doc.create( list, "row" );
    update();
    CHECK( doc.statistics().restyled == 1 );

    load( ".row:nth-child( 2n ) { opacity: 0.5; }" );
    update();
    doc.create( list, "row" );
    update();
    CHECK( doc.statistics().restyled == 1002 );
}

// --- :focus-within ---

TEST_CASE_FIXTURE( css_fixture, ":focus-within: 自分か子孫にフォーカスがある間だけ付く" )
{
    CHECK( load( ".field:focus-within { opacity: 0.5; } .field:not( :focus-within ) .hint { opacity: 0.25; }" ).messages.empty() );
    visual_style focusable;
    focusable.focusable = true;
    const auto make = [ & ] {
        const node field = doc.create( doc.root(), "field" );
        doc.create( field, "hint" );
        return std::pair( field, doc.create( doc.create( field ), "input", sized( 20.0f, 20.0f ), focusable ) );
    };
    const auto [ a, a_input ] = make();
    const auto [ b, b_input ] = make();
    interaction input( doc );
    const auto focus = [ & ]( node n ) {
        input.set_focus( n, input_source::keyboard );
        input.process( {}, {}, 0.016f );
        update();
    };
    focus( {} );
    CHECK( doc.visual( a ).opacity == 1.0f );
    CHECK( doc.visual( doc.first_child( a ) ).opacity == 0.25f );
    focus( a_input );
    CHECK( doc.visual( a ).opacity == 0.5f );
    CHECK( doc.visual( doc.first_child( a ) ).opacity == 1.0f );
    CHECK( doc.visual( b ).opacity == 1.0f );
    CHECK( ( doc.state( a_input ) & state_bit::focus_within ) != 0 );   // 自分にも付く(CSS と同じ)
    focus( b_input );
    CHECK( doc.visual( a ).opacity == 1.0f );
    CHECK( doc.visual( b ).opacity == 0.5f );
    focus( {} );
    CHECK( doc.visual( b ).opacity == 1.0f );
}
