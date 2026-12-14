// 間の線で大きさを変える区画(ne/ui/split_view.h)

#include "ne/ui/split_view.h"
#include "support/pointer_input.h"

#include <doctest/doctest.h>

using namespace ne;
using namespace ne::ui;
using namespace ne::test;

namespace
{
    struct split_fixture
    {
        text_system text;
        document doc{ text };
        interaction input{ doc };
        glm::vec2 viewport{ 800.0f, 400.0f };

        split_fixture()
        {
            doc.edit_layout( doc.root() ).direction = flex_direction::row;
            doc.edit_layout( doc.root() ).align_items = align::stretch;
        }

        void frame( split_view& view, const platform::input_state& raw = at( glm::vec2( -10.0f ) ) )
        {
            input.process( raw, {}, 0.016f );
            view.process();
            doc.update( viewport, 1.0f, 0.016f );
        }
        float width( node n ) const { return doc.bounds( n ).width(); }
        glm::vec2 center( node n ) const { return ( doc.bounds( n ).min + doc.bounds( n ).max ) * 0.5f; }
    };
}

TEST_CASE_FIXTURE( split_fixture, "split_view: 大きさのある区画と grow の区画。線は区画の間" )
{
    split_view view( doc, input, doc.root(), { .panes = { { .size = 200.0f, .min = 100.0f }, { .min = 100.0f, .grow = true }, { .size = 150.0f, .min = 80.0f } } } );
    frame( view );
    REQUIRE( view.count() == 3 );
    CHECK( width( view.pane( 0 ) ) == doctest::Approx( 200.0f ) );
    CHECK( width( view.pane( 2 ) ) == doctest::Approx( 150.0f ) );
    CHECK( width( view.pane( 1 ) ) == doctest::Approx( 800.0f - 200.0f - 150.0f - 8.0f ) );   // 線 2 本
    CHECK( doc.bounds( view.bar( 0 ) ).min.x == doctest::Approx( 200.0f ) );
    CHECK_FALSE( view.bar( 2 ).valid() );
}

TEST_CASE_FIXTURE( split_fixture, "split_view: 線をドラッグすると隣の 2 つの間で大きさを移し、min を守る" )
{
    split_view view( doc, input, doc.root(), { .panes = { { .size = 200.0f, .min = 100.0f }, { .min = 100.0f, .grow = true }, { .size = 150.0f, .min = 80.0f } } } );
    frame( view );
    const glm::vec2 bar = center( view.bar( 0 ) );
    frame( view, press_at( bar ) );
    CHECK_FALSE( view.changed() );
    frame( view, held_at( bar + glm::vec2( 40.0f, 0.0f ) ) );
    const bool moved = view.changed();
    frame( view, release_at( bar + glm::vec2( 40.0f, 0.0f ) ) );
    CHECK( ( moved || view.changed() ) );   // 大きさを変えたフレームは changed()
    CHECK( view.size( 0 ) == doctest::Approx( 240.0f ) );
    frame( view );
    CHECK_FALSE( view.changed() );
    CHECK( width( view.pane( 0 ) ) == doctest::Approx( 240.0f ) );
    CHECK( width( view.pane( 2 ) ) == doctest::Approx( 150.0f ) );   // 反対側は変わらない

    // 右の線を大きく左へ: grow の区画は min で止まる
    const glm::vec2 right = center( view.bar( 1 ) );
    frame( view, press_at( right ) );
    frame( view, held_at( right - glm::vec2( 600.0f, 0.0f ) ) );
    frame( view, release_at( right - glm::vec2( 600.0f, 0.0f ) ) );
    CHECK( width( view.pane( 1 ) ) == doctest::Approx( 100.0f ) );
    CHECK( view.size( 2 ) == doctest::Approx( 800.0f - 240.0f - 100.0f - 8.0f ) );

    view.set_size( 0, 10.0f );   // min より小さくしない
    CHECK( view.size( 0 ) == 100.0f );
}

TEST_CASE_FIXTURE( split_fixture, "split_view: 外が狭くなれば grow の区画が縮み、足りなければ大きさのある区画も min まで縮む" )
{
    split_view view( doc, input, doc.root(), { .panes = { { .size = 200.0f, .min = 100.0f }, { .min = 50.0f, .grow = true }, { .size = 200.0f, .min = 100.0f } } } );
    viewport = glm::vec2( 500.0f, 400.0f );
    frame( view );
    CHECK( width( view.pane( 1 ) ) == doctest::Approx( 92.0f ) );
    viewport = glm::vec2( 300.0f, 400.0f );
    frame( view );
    CHECK( width( view.pane( 0 ) ) >= 100.0f - 0.01f );
    CHECK( width( view.pane( 2 ) ) >= 100.0f - 0.01f );
    CHECK( width( view.pane( 1 ) ) >= 50.0f - 0.01f );
}

TEST_CASE_FIXTURE( split_fixture, "split_view: 区画は中身を切る(狭い区画の中身が隣に重ならない)" )
{
    split_view view( doc, input, doc.root(), { .panes = { { .size = 100.0f, .min = 50.0f }, { .min = 50.0f, .grow = true } } } );
    frame( view );
    CHECK( doc.layout( view.pane( 0 ) ).overflow == overflow::hidden );
    CHECK( doc.layout( view.pane( 1 ) ).overflow == overflow::hidden );
}

TEST_CASE_FIXTURE( split_fixture, "split_view: 向きを替えると縦に積み、区画の大きさは新しい向きに使う。線のドラッグも新しい向き" )
{
    split_view view( doc, input, doc.root(), { .panes = { { .size = 100.0f, .min = 50.0f }, { .min = 50.0f, .grow = true } } } );
    frame( view );
    CHECK( view.row() );
    view.set_direction( flex_direction::column );
    frame( view );
    CHECK_FALSE( view.row() );
    const rect first = doc.bounds( view.pane( 0 ) );
    const rect second = doc.bounds( view.pane( 1 ) );
    CHECK( first.height() == doctest::Approx( 100.0f ) );
    CHECK( first.width() == doctest::Approx( doc.bounds( view.box() ).width() ) );
    CHECK( second.min.y > first.max.y );
    CHECK( doc.bounds( view.bar( 0 ) ).width() == doctest::Approx( first.width() ) );
    view.set_direction( flex_direction::row );
    frame( view );
    CHECK( doc.bounds( view.pane( 0 ) ).width() == doctest::Approx( 100.0f ) );
    CHECK( doc.bounds( view.pane( 0 ) ).height() == doctest::Approx( doc.bounds( view.box() ).height() ) );
}
