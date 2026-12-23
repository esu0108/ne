// 大きさ・余白・位置のトランジション(document_motion.cpp)。auto との間も動く

#include "ne/ui/document.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/widgets.h"

#include <doctest/doctest.h>

#include <string>
#include <string_view>

using namespace ne;
using namespace ne::ui;

namespace
{
    // 幅 400 の縦並びのパネルに box(中身は高さ 80)と after を置く
    struct motion_fixture
    {
        text_system text;
        document doc{ text };
        style_sheet sheet;
        node panel = doc.create( doc.root(), "panel" );
        node box = doc.create( panel, "box" );
        node content = doc.create( box, "content" );
        node after = doc.create( panel, "after" );

        motion_fixture()
        {
            doc.edit_layout( doc.root() ).align_items = align::start;
            doc.set_style_sheet( &sheet );
        }
        void load( std::string_view rules )
        {
            sheet.clear();
            const style_parse_result r = parse_style_sheet( ".panel { width: 400px; flex-direction: column; } .content { width: 50px; height: 80px; flex-shrink: 0; }"
                                                            ".after { height: 10px; } " +
                                                                std::string( rules ),
                                                            sheet, "motion.nss" );
            CHECK( r.messages.empty() );
            step( 0.0f );
        }
        void step( float seconds, float scale = 1.0f ) { doc.update( glm::vec2( 1000.0f, 800.0f ) * scale, scale, seconds ); }
        void open( bool on = true )
        {
            doc.toggle_class( box, "open", on );
            step( 0.0f );
        }
        glm::vec2 size() const { return doc.bounds( box ).size(); }
    };
}

TEST_CASE_FIXTURE( motion_fixture, "大きさのトランジション: 高さ 0 から auto(中身の高さ)へ開き、後の要素も一緒にずれる。閉じるときも途中からも動く" )
{
    load( ".box { height: 0; overflow: hidden; transition: height 1s linear; } .box.open { height: auto; }" );
    CHECK( size() == glm::vec2( 400.0f, 0.0f ) );
    open();
    CHECK( size().y == 0.0f );   // 動き始めは今の大きさ(測った行き先を見せない)
    CHECK( doc.animating() );
    step( 0.25f );
    CHECK( size().y == doctest::Approx( 20.0f ) );
    CHECK( doc.bounds( after ).min.y == doctest::Approx( 20.0f ) );
    step( 0.25f );
    CHECK( size().y == doctest::Approx( 40.0f ) );
    open( false );   // 途中で閉じる
    CHECK( size().y == doctest::Approx( 40.0f ) );
    step( 0.5f );
    CHECK( size().y == doctest::Approx( 20.0f ) );
    open();   // また開く
    step( 0.5f );
    CHECK( size().y == doctest::Approx( 50.0f ) );
    step( 0.6f );
    CHECK( size().y == 80.0f );
    CHECK_FALSE( doc.animating() );
    CHECK( doc.layout( box ).height.is_auto() );   // 着いたら書いた値: 中身が変われば付いていく
    doc.edit_layout( content ).min_height = length::px( 120.0f );
    step( 0.0f );
    CHECK( size().y == 120.0f );
    step( 0.0f );
    CHECK( doc.statistics().laid_out == 0 );
}

TEST_CASE_FIXTURE( motion_fixture, "大きさのトランジション: 引き伸ばし・max-width・中身の大きさ・割合・Grid・倍率 2 のどれでも、着いたときの大きさへ動く" )
{
    const auto widths = [ & ]( const std::string& from, const std::string& to, const std::string& more = {}, float scale = 1.0f ) {
        doc.remove_class( box, "open" );
        load( ".box { " + from + " transition: none; } .box.open { " + to + " transition: width 1s linear; } " + more );
        step( 0.0f, scale );
        doc.add_class( box, "open" );
        step( 0.0f, scale );
        const float start = size().x;
        step( 0.5f, scale );
        const float half = size().x;
        step( 0.6f, scale );
        return glm::vec3( start, half, size().x );
    };
    CHECK( widths( "width: 100px;", "width: auto;" ) == glm::vec3( 100.0f, 250.0f, 400.0f ) );
    CHECK( widths( "width: auto;", "width: 100px;" ) == glm::vec3( 400.0f, 250.0f, 100.0f ) );
    CHECK( widths( "width: 100px;", "width: auto; max-width: 300px;" ) == glm::vec3( 100.0f, 200.0f, 300.0f ) );
    CHECK( widths( "width: auto;", "width: fit-content;" ) == glm::vec3( 400.0f, 225.0f, 50.0f ) );
    CHECK( widths( "width: 100px;", "width: 50%;" ) == glm::vec3( 100.0f, 150.0f, 200.0f ) );
    CHECK( widths( "width: 25%;", "width: 75%;" ) == glm::vec3( 100.0f, 200.0f, 300.0f ) );
    CHECK( widths( "width: 100px;", "width: min( 100%, 300px );" ) == glm::vec3( 100.0f, 200.0f, 300.0f ) );
    CHECK( widths( "width: 100px;", "width: auto;", ".panel { display: grid; grid-template-columns: 200px 1fr; }" ) == glm::vec3( 100.0f, 150.0f, 200.0f ) );
    CHECK( widths( "width: 100px;", "width: auto;", {}, 2.0f ) == glm::vec3( 200.0f, 500.0f, 800.0f ) );
}

TEST_CASE_FIXTURE( motion_fixture, "大きさのトランジション: 一緒に変わる項目(枠線・余白)も着いた値で測り、開いて出す display とは一緒に動かさない" )
{
    load( ".box { height: 0; overflow: hidden; transition: all 1s linear; } .box.open { height: auto; padding: 10px 0; border: 2px #ffffff; }" );
    open();
    step( 0.5f );
    CHECK( doc.layout( box ).padding.top == doctest::Approx( 5.0f ) );
    CHECK( size().y == doctest::Approx( 52.0f ) );   // 80 + 20 + 4 の半分
    step( 0.6f );
    CHECK( size().y == 104.0f );

    doc.remove_class( box, "open" );
    load( ".box { display: none; height: 0; transition: height 1s linear; } .box.open { display: flex; height: 60px; }" );
    step( 2.0f );
    open();
    CHECK( size().y == 60.0f );
    CHECK_FALSE( doc.animating() );
}

TEST_CASE_FIXTURE( motion_fixture, "大きさのトランジション: 先祖が隠れている間と、先祖が見えるようになるのと同時の変化は動かさない。その後の変化は動く" )
{
    load( ".panel.hidden { display: none; } .box { width: 80%; transition: width 1s linear; }"
          ".box.low { width: 20%; } .box.open { width: 60%; }" );
    doc.add_class( panel, "hidden" );
    step( 0.0f );
    doc.remove_class( panel, "hidden" );   // 見せるのと同時に変える
    doc.add_class( box, "low" );
    step( 0.0f );
    CHECK( size().x == doctest::Approx( 80.0f ) );
    CHECK_FALSE( doc.animating() );
    open();
    step( 0.5f );
    CHECK( size().x == doctest::Approx( 160.0f ) );   // 20% と 60% の間
    step( 0.6f );

    doc.add_class( panel, "hidden" );
    step( 0.0f );
    doc.remove_class( box, "open" );   // 隠れている間に変える
    step( 0.0f );
    CHECK_FALSE( doc.animating() );
    doc.remove_class( panel, "hidden" );
    step( 0.0f );
    CHECK( size().x == doctest::Approx( 80.0f ) );
    open();   // 見えるようになった後の変化は動く
    CHECK( doc.animating() );
}

TEST_CASE_FIXTURE( motion_fixture, "余白・間隔・位置・flex-grow のトランジション。数でない値(auto・none)との間はすぐに変わる" )
{
    load( ".box { position: relative; left: 0; margin: 0; padding: 0; transition: all 1s linear; }"
          ".box.open { left: calc( 10% + 20px ); margin: 0 0 40px 0; padding: 10px; gap: 8px; flex-grow: 2; max-height: 50px; min-height: 30px; }" );
    open();
    CHECK( doc.layout( box ).max_height == length::px( 50.0f ) );   // none から
    CHECK( doc.layout( box ).min_height == length::px( 30.0f ) );
    step( 0.5f );
    const layout_style& l = doc.layout( box );
    CHECK( l.inset.left == offset_length( 10.0f, 5.0f ) );
    CHECK( doc.bounds( box ).min.x == doctest::Approx( 30.0f ) );
    CHECK( l.margin.bottom == doctest::Approx( 20.0f ) );
    CHECK( l.padding.left == doctest::Approx( 5.0f ) );
    CHECK( l.gap.x == doctest::Approx( 4.0f ) );
    CHECK( l.flex_grow == doctest::Approx( 1.0f ) );

    doc.remove_class( box, "open" );
    load( ".box { width: 100px; margin-left: 0; transition: all 1s linear; } .box.open { margin-left: auto; }" );
    step( 2.0f );
    open();
    CHECK( doc.bounds( box ).min.x == 300.0f );
}

TEST_CASE_FIXTURE( motion_fixture, "大きさのトランジション: 行き先を測っても、スクロールの量は変えない" )
{
    load( ".box { height: 40px; overflow: scroll; transition: height 1s linear; } .box.open { height: auto; }" );
    doc.set_scroll( box, glm::vec2( 0.0f, 30.0f ) );
    open();
    CHECK( doc.scroll( box ).y == 30.0f );
    step( 0.5f );   // 高さ 60: ずらせるのは 20 まで
    CHECK( doc.scroll( box ).y == doctest::Approx( 20.0f ) );
}

TEST_CASE( "進み具合の棒: .nss に width のトランジションを書くと、値が飛んでも滑らかに伸びる" )
{
    text_system text;
    document doc( text );
    style_sheet sheet;
    parse_style_sheet( ".ne-progress { width: 200px; } .ne-progress-fill { transition: width 1s linear; }", sheet );
    doc.set_style_sheet( &sheet );
    progress_bar bar( doc, doc.root() );
    const auto step = [ & ]( float seconds ) { doc.update( glm::vec2( 800.0f, 600.0f ), 1.0f, seconds ); };
    step( 0.0f );
    bar.set_value( 0.5f );
    step( 0.0f );
    step( 0.5f );
    CHECK( doc.bounds( bar.fill() ).width() == doctest::Approx( 50.0f ) );
    step( 0.5f );
    CHECK( doc.bounds( bar.fill() ).width() == doctest::Approx( 100.0f ) );
}
