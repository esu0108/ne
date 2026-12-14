// 元に戻すの共通の形と、状態を文字列にコピーする履歴(engine/src/editor/edit_history.h)

#include "editor/edit_history.h"

#include <doctest/doctest.h>

#include <string>

using namespace ne;

namespace
{
    struct snapshot_fixture
    {
        std::string value = "a";
        int restores = 0;
        editor::snapshot_history history{ [ this ] { return value; },
                                          [ this ]( std::string_view text ) {
                                              value = std::string( text );
                                              ++restores;
                                              history.changed( "戻す間" );   // 戻す間の知らせは記録しない
                                          },
                                          3 };

        void edit( std::string next, std::string_view name = "変更", bool interacting = false )
        {
            value = std::move( next );
            history.changed( name );
            history.update( interacting );
        }
    };
}

TEST_CASE_FIXTURE( snapshot_fixture, "snapshot_history: 変えたら 1 つの操作。戻す・やり直すで状態を書き戻す" )
{
    history.reset();
    CHECK_FALSE( history.can_undo() );
    CHECK_FALSE( history.modified() );

    edit( "b", "足す" );
    REQUIRE( history.can_undo() );
    CHECK( history.undo_name() == "足す" );
    CHECK( history.modified() );

    history.undo();
    CHECK( value == "a" );
    CHECK( restores == 1 );
    CHECK_FALSE( history.modified() );   // 保存した状態に戻った
    CHECK( history.redo_name() == "足す" );
    history.update( false );
    CHECK( history.size() == 1 );        // 戻す間の changed() は残らない

    history.redo();
    CHECK( value == "b" );
    CHECK_FALSE( history.can_redo() );
}

TEST_CASE_FIXTURE( snapshot_fixture, "snapshot_history: interacting の間はまとめ、名前は最初のもの。同じ状態に戻したら残さない" )
{
    history.reset();
    edit( "b", "ドラッグ", true );
    edit( "c", "別の名前", true );
    CHECK_FALSE( history.can_undo() );
    history.update( false );
    REQUIRE( history.size() == 1 );
    CHECK( history.undo_name() == "ドラッグ" );
    history.undo();
    CHECK( value == "a" );

    history.redo();
    edit( "a", "戻した", true );
    edit( "c", "戻した", false );   // c → a → c: 前と同じ
    CHECK( history.size() == 1 );
}

TEST_CASE_FIXTURE( snapshot_fixture, "snapshot_history: 新しい操作でやり直しを捨て、上限を超えたら古いものを捨てる。保存した位置を覚える" )
{
    history.reset();
    edit( "b" );
    history.mark_saved();
    CHECK_FALSE( history.modified() );
    history.undo();
    CHECK( history.modified() );
    edit( "x" );   // やり直し(b)を捨てる: 保存した状態にはもう戻れない
    CHECK_FALSE( history.can_redo() );
    history.undo();
    CHECK( value == "a" );
    CHECK( history.modified() );

    history.reset();
    for( const char* v : { "1", "2", "3", "4" } )
    {
        edit( v );
    }
    CHECK( history.size() == 3 );
    history.undo();
    history.undo();
    history.undo();
    CHECK( value == "1" );   // 最初の操作(a → 1)は捨てた
    CHECK_FALSE( history.can_undo() );
    CHECK( history.modified() );   // 保存した状態(a)は捨てた所
}

TEST_CASE_FIXTURE( snapshot_fixture, "snapshot_history: 待っている変化は commit() と undo() で操作になる" )
{
    history.reset();
    value = "b";
    history.changed( "変更" );
    CHECK( history.modified() );
    history.commit();
    CHECK( history.size() == 1 );

    value = "c";
    history.changed( "変更" );
    history.undo();   // 先に c を操作にしてから戻す
    CHECK( value == "b" );
    CHECK( history.size() == 2 );
}
