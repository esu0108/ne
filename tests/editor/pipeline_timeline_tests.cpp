// GPU プロファイラ(engine/src/editor/pipeline_timeline.h)

#include "editor/editor_theme.h"
#include "editor/pipeline_timeline.h"
#include "ne/app/sub_windows.h"
#include "ne/editor/editor_texts.h"
#include "ne/ui/ui_root.h"
#include "support/fake_window.h"
#include "support/pointer_input.h"
#include "support/ui_fixture.h"
#include "support/ui_input.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::test;

namespace
{
    using render::queue_type;

    // gbuffer(Graphics 0〜2 ms)・ssao(Compute 0.5〜1.5 ms)・tonemap(Graphics 2〜3 ms)。エディタのパスと除いたパスもある
    app::pipeline_report report()
    {
        app::pipeline_report r;
        r.graph.resources = { { .name = "depth" }, { .name = "ao" }, { .name = "back", .imported = true } };
        r.graph.passes = { { .name = "gbuffer", .scope = "opaque", .writes = { 0 } },
                           { .name = "ssao", .scope = "ssao", .queue = queue_type::async_compute, .reads = { 0 }, .writes = { 1 } },
                           { .name = "outline", .scope = "editor_outline", .reads = { 0 } },
                           { .name = "unused", .scope = "ssao", .culled = true },
                           { .name = "tonemap", .scope = "tonemap", .reads = { 1 }, .writes = { 2 } } };
        return r;
    }

    std::vector<render::rg_pass_timing> timings()
    {
        return { { .name = "gbuffer", .scope = "opaque", .milliseconds = 2.0f, .start_ms = 0.0f },
                 { .name = "ssao", .scope = "ssao", .queue = queue_type::async_compute, .milliseconds = 1.0f, .start_ms = 0.5f },
                 { .name = "outline", .scope = "editor_outline", .milliseconds = 0.1f, .start_ms = 2.0f },
                 { .name = "tonemap", .scope = "tonemap", .milliseconds = 1.0f, .start_ms = 2.0f } };
    }

    struct timeline_fixture : ui_fixture
    {
        timeline_fixture() : ui_fixture( glm::vec2( 1400.0f, 600.0f ) )
        {
            editor::add_editor_texts( texts );
            doc.edit_layout( doc.root() ).direction = ui::flex_direction::column;
            timeline = std::make_unique<editor::pipeline_timeline>( doc, input, doc.root(), texts );
            frame();
        }
        ~timeline_fixture() override { timeline.reset(); }

        void frame( const platform::input_state& raw = at( glm::vec2( -10.0f ) ) )
        {
            ui_frame( raw, 0.016f, [ & ]( const platform::input_state& ) { timeline->process( raw, 1.0f, 0.016f ); } );
        }

        // アニメーションが終わるまで(と、終わった範囲で並べる 1 フレーム)
        void settle()
        {
            for( int i = 0; i < 120 && timeline->view().animating(); ++i )
            {
                frame();
            }
            frame();
        }

        void show( bool measured )
        {
            const std::vector<render::rg_pass_timing> t = timings();
            timeline->show( report(), measured ? &t : nullptr );
            frame();
            frame();   // 幅は並べた後の段の幅から
        }

        const editor::pipeline_timeline::pass& pass( std::string_view name ) const
        {
            const auto list = timeline->passes();
            const auto it = std::ranges::find( list, name, &editor::pipeline_timeline::pass::name );
            REQUIRE( it != list.end() );
            return *it;
        }
        float width( std::string_view name ) const { return doc.bounds( pass( name ).block ).width(); }

        editor::text_catalog texts;
        std::unique_ptr<editor::pipeline_timeline> timeline;
    };
}

TEST_CASE( "pipeline_timeline: スタイルシートに知らない項目や書き間違いが無い" )
{
    ui::style_sheet sheet;
    const ui::style_parse_result parsed = ui::parse_style_sheet( editor::themed( editor::pipeline_timeline::style_text() ), sheet, "test.nss" );
    CHECK_MESSAGE( parsed.errors == 0, ( parsed.messages.empty() ? std::string() : parsed.messages.front() ) );
    CHECK( parsed.messages.empty() );
}

TEST_CASE_FIXTURE( timeline_fixture, "pipeline_timeline: 幅は GPU 時間、横の位置は開始の時刻。キューごとの段。エディタのパスと除いたパスは出さない" )
{
    show( true );
    REQUIRE( timeline->passes().size() == 3 );
    CHECK( timeline->measured() );
    CHECK( doc.parent( pass( "gbuffer" ).block ) == timeline->lane( queue_type::graphics ) );
    CHECK( doc.parent( pass( "ssao" ).block ) == timeline->lane( queue_type::async_compute ) );
    CHECK( doc.parent( pass( "tonemap" ).block ) == timeline->lane( queue_type::graphics ) );
    CHECK( width( "gbuffer" ) == doctest::Approx( width( "tonemap" ) * 2.0f ).epsilon( 0.02 ) );
    CHECK( width( "ssao" ) == doctest::Approx( width( "tonemap" ) ).epsilon( 0.02 ) );
    // ssao は gbuffer の始まりから 0.5 ms、tonemap は gbuffer の終わりから
    const float px_per_ms = width( "tonemap" );
    CHECK( doc.bounds( pass( "ssao" ).block ).min.x - doc.bounds( pass( "gbuffer" ).block ).min.x == doctest::Approx( px_per_ms * 0.5f ).epsilon( 0.05 ) );
    CHECK( doc.bounds( pass( "tonemap" ).block ).min.x == doctest::Approx( doc.bounds( pass( "gbuffer" ).block ).max.x ).epsilon( 0.01 ) );
    // 全体は 3 ms(エディタのパスは数えない)、Compute の並走は 1 ms
    CHECK( doc.text( timeline->summary() ) == "3.00 ms" );
    CHECK( doc.bounds( pass( "tonemap" ).block ).max.x <= doc.bounds( timeline->track() ).max.x + 0.5f );   // 全体が見えている
}

TEST_CASE_FIXTURE( timeline_fixture, "pipeline_timeline: 測っていなければ同じ幅で動く順に並べ、測るボタンで頼む" )
{
    show( false );
    REQUIRE( timeline->passes().size() == 3 );
    CHECK_FALSE( timeline->measured() );
    CHECK( width( "gbuffer" ) == doctest::Approx( width( "tonemap" ) ).epsilon( 0.02 ) );
    CHECK( doc.bounds( pass( "ssao" ).block ).min.x < doc.bounds( pass( "tonemap" ).block ).min.x );
    CHECK( doc.text( timeline->summary() ) == "-" );

    frame( click_at( center( timeline->measure_button() ) ) );
    CHECK( timeline->measure_requested() );
    frame();
    CHECK_FALSE( timeline->measure_requested() );
    timeline->set_measuring( true );
    frame();
    frame( click_at( center( timeline->measure_button() ) ) );
    CHECK_FALSE( timeline->measure_requested() );   // 測っている間は押せない
}

TEST_CASE_FIXTURE( timeline_fixture, "pipeline_timeline: ホイールでカーソルの所を中心に拡大し、ドラッグで動かし、ダブルクリックで全体に戻す" )
{
    show( true );
    const float span = timeline->view().span();
    const glm::vec2 at_tonemap = center( pass( "tonemap" ).block );
    platform::input_state wheel = at( at_tonemap );
    wheel.wheel = 3.0f;
    frame( wheel );
    settle();
    CHECK( timeline->view().span() < span * 0.6f );
    CHECK( center( pass( "tonemap" ).block ).x == doctest::Approx( at_tonemap.x ).epsilon( 0.02 ) );   // カーソルの下は動かない
    CHECK( width( "tonemap" ) > width( "ssao" ) * 0.99f );

    const float start = timeline->view().start();
    const glm::vec2 from = center( timeline->lane( queue_type::async_compute ) ) + glm::vec2( 200.0f, 0.0f );
    frame( press_at( from ) );
    frame( held_at( from - glm::vec2( 20.0f, 0.0f ) ) );
    frame( held_at( from - glm::vec2( 100.0f, 0.0f ) ) );
    frame( release_at( from - glm::vec2( 100.0f, 0.0f ) ) );
    frame();
    CHECK( timeline->view().start() > start );   // 左へドラッグ: 後ろの時刻が見える

    frame( double_click_at( center( timeline->lane( queue_type::async_compute ) ) ) );
    CHECK( timeline->view().animating() );   // 全体に戻すのもアニメーション
    settle();
    CHECK( timeline->view().span() == doctest::Approx( span ) );
}

TEST_CASE_FIXTURE( timeline_fixture, "pipeline_timeline: ホイールの拡大・縮小はアニメーション。途中もカーソルの下は動かず、続けて回すと目標に掛け足す。ドラッグで止まる" )
{
    show( true );
    const float span = timeline->view().span();
    const glm::vec2 at_tonemap = center( pass( "tonemap" ).block );
    platform::input_state wheel = at( at_tonemap );
    wheel.wheel = 2.0f;
    frame( wheel );
    CHECK( timeline->view().animating() );
    CHECK( timeline->view().target_span() == doctest::Approx( span * 0.64f ) );
    CHECK( timeline->view().span() < span );                         // 動き始めた
    CHECK( timeline->view().span() > timeline->view().target_span() );       // まだ途中
    frame();
    CHECK( center( pass( "tonemap" ).block ).x == doctest::Approx( at_tonemap.x ).epsilon( 0.02 ) );   // 途中もカーソルの下は動かない

    frame( wheel );   // 途中でもう一度: 目標に掛け足す
    CHECK( timeline->view().target_span() == doctest::Approx( span * 0.64f * 0.64f ) );
    settle();
    CHECK_FALSE( timeline->view().animating() );
    CHECK( timeline->view().span() == doctest::Approx( span * 0.64f * 0.64f ) );
    CHECK( center( pass( "tonemap" ).block ).x == doctest::Approx( at_tonemap.x ).epsilon( 0.02 ) );

    // 縮小の途中でドラッグすると、その場で止まる
    wheel.wheel = -2.0f;
    frame( wheel );
    REQUIRE( timeline->view().animating() );
    const glm::vec2 from = center( timeline->lane( queue_type::async_compute ) );
    frame( press_at( from ) );
    frame( held_at( from - glm::vec2( 20.0f, 0.0f ) ) );
    frame( held_at( from - glm::vec2( 40.0f, 0.0f ) ) );
    CHECK_FALSE( timeline->view().animating() );
    const float stopped = timeline->view().span();
    frame( release_at( from - glm::vec2( 40.0f, 0.0f ) ) );
    frame();
    CHECK( timeline->view().span() == doctest::Approx( stopped ) );
    CHECK( timeline->view().target_span() == doctest::Approx( stopped ) );
}

TEST_CASE_FIXTURE( timeline_fixture, "pipeline_timeline: パスを押すと選び詳細を出し、リソースを押すと使うパスを目立たせる" )
{
    show( true );
    frame( click_at( center( pass( "ssao" ).block ) ) );
    REQUIRE( timeline->selected() );
    CHECK( timeline->passes()[ *timeline->selected() ].name == "ssao" );
    REQUIRE( timeline->feature_clicked() );
    CHECK( *timeline->feature_clicked() == "ssao" );
    frame();
    CHECK_FALSE( timeline->feature_clicked() );
    CHECK( doc.has_class( pass( "ssao" ).block, "tl-selected" ) );

    // ssao の読み込み(depth)・書き込み(ao)。ao を押すと、ao を使う ssao と tonemap を目立たせる
    REQUIRE( timeline->resource_chip( 1 ).valid() );
    frame( click_at( center( timeline->resource_chip( 1 ) ) ) );
    frame();
    CHECK( doc.has_class( pass( "ssao" ).block, "tl-uses" ) );
    CHECK( doc.has_class( pass( "tonemap" ).block, "tl-uses" ) );
    CHECK_FALSE( doc.has_class( pass( "gbuffer" ).block, "tl-uses" ) );
    CHECK( doc.has_class( pass( "gbuffer" ).block, "tl-dim" ) );

    // 測り直しても選んだパスは残る
    show( true );
    REQUIRE( timeline->selected() );
    CHECK( timeline->passes()[ *timeline->selected() ].name == "ssao" );

    // 機能を選ぶと、ほかの機能のパスを薄く
    frame( click_at( center( timeline->resource_chip( 1 ) ) ) );   // リソースの選択を外す
    timeline->set_feature( "opaque" );
    frame();
    CHECK_FALSE( doc.has_class( pass( "gbuffer" ).block, "tl-dim" ) );
    CHECK( doc.has_class( pass( "tonemap" ).block, "tl-dim" ) );
}

TEST_CASE( "make_pipeline_profile: パスと時間をまとめる。トータル・キューごと・並走・機能ごと。測っていなければ 1 ms ずつ" )
{
    const std::vector<render::rg_pass_timing> t = timings();
    const editor::pipeline_profile measured = editor::make_pipeline_profile( report(), &t );
    REQUIRE( measured.passes.size() == 3 );   // エディタのパスと除いたパスは入れない
    CHECK( measured.culled == 1 );
    CHECK( measured.measured );
    CHECK( measured.total_ms() == doctest::Approx( 3.0f ) );
    CHECK( measured.graphics_ms == doctest::Approx( 3.0f ) );
    CHECK( measured.compute_ms == doctest::Approx( 1.0f ) );
    CHECK( measured.overlap_ms == doctest::Approx( 1.0f ) );
    REQUIRE( measured.features.size() == 3 );
    CHECK( measured.features[ 0 ].scope == "opaque" );
    CHECK( measured.features[ 0 ].ms == doctest::Approx( 2.0f ) );
    CHECK( measured.resources.size() == 3 );

    const editor::pipeline_profile plain = editor::make_pipeline_profile( report(), nullptr );
    CHECK_FALSE( plain.measured );
    CHECK( plain.passes[ 2 ].start_ms == doctest::Approx( 2.0f ) );
    CHECK( plain.passes[ 2 ].ms == doctest::Approx( 1.0f ) );
    CHECK( plain.signature != measured.signature );   // 測ったかどうかで見せ直す
}

TEST_CASE_FIXTURE( timeline_fixture, "pipeline_timeline: 目盛りの要素は拡大・縮小しても作り直さず使い回す" )
{
    show( true );
    const std::size_t nodes = doc.statistics().nodes;
    platform::input_state wheel = at( center( pass( "tonemap" ).block ) );
    for( int i = 0; i < 6; ++i )
    {
        wheel.wheel = i < 3 ? 1.0f : -1.0f;
        frame( wheel );
        settle();
    }
    CHECK( doc.statistics().nodes <= nodes + 64 );   // 増えても上限まで(捨てて作り直さない)
    const std::size_t after = doc.statistics().nodes;
    frame( wheel );
    frame();
    CHECK( doc.statistics().nodes == after );
}
