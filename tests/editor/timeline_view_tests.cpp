// GPU プロファイラのタイムラインの範囲とアニメーション(engine/src/editor/timeline_view.h)

#include "editor/timeline_view.h"

#include <doctest/doctest.h>

using namespace ne;

namespace
{
    void settle( editor::timeline_view& view )
    {
        for( int i = 0; i < 200 && view.animating(); ++i )
        {
            view.advance( 0.016f );
        }
    }
}

TEST_CASE( "timeline_view: 全体を見せる・行き過ぎない・すぐに動かす" )
{
    editor::timeline_view view;
    view.set_content_end( 10.0f );
    view.fit( false );
    CHECK_FALSE( view.animating() );
    CHECK( view.start() == doctest::Approx( -0.1f ) );
    CHECK( view.span() == doctest::Approx( 10.2f ) );

    view.set( 4.0f, 2.0f );
    view.pan( 100.0f );   // 右の端は中身の終わり - 幅の半分まで
    CHECK( view.start() == doctest::Approx( 9.0f ) );
    view.pan( -100.0f );  // 左の端は - 幅の半分まで
    CHECK( view.start() == doctest::Approx( -1.0f ) );

    view.set( 8.0f, 2.0f );
    view.set_content_end( 4.0f );   // 中身が短くなったら直す
    CHECK( view.start() == doctest::Approx( 3.0f ) );
}

TEST_CASE( "timeline_view: 拡大はアニメーション。途中も動かない点はそのまま、続けて頼むと目標に掛け足す" )
{
    editor::timeline_view view;
    view.set_content_end( 10.0f );
    view.set( 0.0f, 10.0f );
    view.zoom( 0.75f, 2.0f );   // 7.5 ms の所を動かさずに 0.64 倍
    CHECK( view.animating() );
    CHECK( view.target_span() == doctest::Approx( 6.4f ) );
    CHECK( view.target_start() == doctest::Approx( 7.5f - 0.75f * 6.4f ) );
    CHECK( view.span() == doctest::Approx( 10.0f ) );   // advance() まで動かない

    CHECK( view.advance( 0.016f ) );
    CHECK( view.span() < 10.0f );
    CHECK( view.span() > 6.4f );
    CHECK( view.start() + 0.75f * view.span() == doctest::Approx( 7.5f ) );   // 動かない点

    view.zoom( 0.75f, 2.0f );   // 途中で: 目標に掛け足す
    CHECK( view.target_span() == doctest::Approx( 6.4f * 0.64f ) );
    view.advance( 0.016f );
    CHECK( view.start() + 0.75f * view.span() == doctest::Approx( 7.5f ) );
    settle( view );
    CHECK_FALSE( view.animating() );
    CHECK( view.span() == doctest::Approx( 6.4f * 0.64f ) );
    CHECK_FALSE( view.advance( 0.016f ) );   // 止まっていれば変わらない
}

TEST_CASE( "timeline_view: 幅は中身の 0.001〜1.5 倍。ダブルクリックの全体もアニメーション。動かせばやめる" )
{
    editor::timeline_view view;
    view.set_content_end( 10.0f );
    view.set( 0.0f, 10.0f );
    view.zoom( 0.5f, 100.0f );
    CHECK( view.target_span() == doctest::Approx( 0.01f ) );
    view.zoom( 0.5f, -200.0f );
    CHECK( view.target_span() == doctest::Approx( 15.0f ) );

    view.set( 2.0f, 1.0f );
    view.fit( true );
    CHECK( view.animating() );
    view.advance( 0.016f );
    view.pan( 0.5f );   // ドラッグ: その場で止める
    CHECK_FALSE( view.animating() );
    CHECK( view.target_span() == doctest::Approx( view.span() ) );
    CHECK( view.target_start() == doctest::Approx( view.start() ) );

    view.set( 0.0f, 10.0f );
    view.animate_to( 3.0f, 10.0f );   // 幅が同じ: 開始を直線で近づける
    settle( view );
    CHECK( view.start() == doctest::Approx( 3.0f ) );
}
