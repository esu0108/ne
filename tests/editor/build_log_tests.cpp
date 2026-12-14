// ランチャーの出力の行(tools/launcher/build_log.h): 絞り込みは今のビルドの行だけ、上限で捨てたときの一覧の変化、結果の行の色、コピーの文字列

#include "build_log.h"

#include <doctest/doctest.h>

using namespace launcher;

TEST_CASE( "build_log: 警告だけ・エラーだけを出し、もう一度選ぶ前の全部に戻せる。絞り込みは今のビルドの行だけ" )
{
    build_log log;
    log.push( "前のビルドの警告", log_kind::warning );
    CHECK_FALSE( log.begin_build().reset );   // 全部を出していれば一覧は変わらない
    log.push( "a.cpp", log_kind::normal );
    log.push( "warning C4100", log_kind::warning );
    log.push( "error C2065", log_kind::error );
    log.push( "warning C4189", log_kind::warning );
    CHECK( log.visible_count() == 5 );

    CHECK( log.set_filter( log_filter::warnings ).reset );
    REQUIRE( log.visible_count() == 2 );
    CHECK( log.visible( 0 ).text == "warning C4100" );
    CHECK( log.visible( 1 ).text == "warning C4189" );
    CHECK( log.visible_text() == "warning C4100\r\nwarning C4189" );

    // 絞り込み中に来た行: 合うものだけ足す
    CHECK( log.push( "b.cpp", log_kind::normal ).appended == 0 );
    CHECK( log.push( "warning C4244", log_kind::warning ).appended == 1 );
    CHECK( log.visible_count() == 3 );

    log.set_filter( log_filter::errors );
    REQUIRE( log.visible_count() == 1 );
    CHECK( log.visible( 0 ).text == "error C2065" );
    CHECK_FALSE( log.set_filter( log_filter::errors ).reset );   // 同じなら何もしない

    log.set_filter( log_filter::all );
    CHECK( log.visible_count() == 7 );
    CHECK( log.visible_text().starts_with( "前のビルドの警告\r\na.cpp" ) );

    // 新しいビルドで全部に戻る。消すと空
    log.set_filter( log_filter::warnings );
    log.begin_build();
    CHECK( log.filter() == log_filter::all );
    log.set_filter( log_filter::warnings );
    CHECK( log.visible_count() == 0 );
    CHECK( log.clear().reset );
    CHECK( log.empty() );
    CHECK( log.filter() == log_filter::all );
    CHECK( log.visible_text().empty() );
}

TEST_CASE( "build_log: 上限を超えたら古い行から捨て、一覧には見えていた分だけ前から減らすと伝える" )
{
    build_log log( 4 );
    log.push( "w1", log_kind::warning );
    log.push( "n1", log_kind::normal );
    log.push( "w2", log_kind::warning );
    log.push( "n2", log_kind::normal );
    const list_change all = log.push( "n3", log_kind::normal );
    CHECK( all.appended == 1 );
    CHECK( all.removed_front == 1 );
    CHECK( log.visible( 0 ).text == "n1" );

    log.set_filter( log_filter::warnings );
    REQUIRE( log.visible_count() == 1 );   // w1 は捨てた
    CHECK( log.push( "n4", log_kind::normal ).removed_front == 0 );   // n1 を捨てた(見えていない)
    const list_change dropped = log.push( "n5", log_kind::normal );   // w2 を捨てた
    CHECK( dropped.removed_front == 1 );
    CHECK( dropped.appended == 0 );
    CHECK( log.visible_count() == 0 );
    log.push( "w3", log_kind::warning );
    REQUIRE( log.visible_count() == 1 );
    CHECK( log.visible( 0 ).text == "w3" );
}

TEST_CASE( "build_log: 結果の行の色を変えると、絞り込みに合えば足し、合わなくなれば作り直す" )
{
    build_log log;
    log.push( "warning C4100", log_kind::warning );
    log.push( "ビルドに失敗しました", log_kind::normal );
    const list_change refreshed = log.set_last_kind( log_kind::error );
    REQUIRE( refreshed.refreshed );
    CHECK( *refreshed.refreshed == 1 );

    log.set_filter( log_filter::errors );
    CHECK( log.visible_count() == 1 );
    CHECK( log.set_last_kind( log_kind::ok ).reset );
    CHECK( log.visible_count() == 0 );
    CHECK( log.set_last_kind( log_kind::error ).appended == 1 );
    CHECK( log.visible_count() == 1 );
    REQUIRE( log.last() );
    CHECK( log.last()->kind == log_kind::error );
}
