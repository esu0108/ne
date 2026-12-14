// ファイルの監視とテキストのファイルのタブの共通(engine/src/editor/watched_file.h・text_file_document.h)

#include "editor/text_file_document.h"
#include "editor/watched_file.h"
#include "support/read_file.h"
#include "support/test_assets.h"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

using namespace ne;

namespace
{
    void write( const std::filesystem::path& path, std::string_view text )
    {
        std::filesystem::create_directories( path.parent_path() );
        std::ofstream out( path, std::ios::binary | std::ios::trunc );
        out << text;
    }

    using test::read_text;

    void touch( const std::filesystem::path& path, int seconds )
    {
        std::filesystem::last_write_time( path, std::filesystem::file_time_type::clock::now() + std::chrono::seconds( seconds ) );
    }

    // 文字を行の数として読むだけのタブ
    class line_document final : public editor::text_file_document
    {
    public:
        line_document( std::filesystem::path path, editor::cook_request saved, bool empty_when_missing )
            : text_file_document( std::move( path ), std::move( saved ) ), m_empty_when_missing( empty_when_missing )
        {
            open();
        }

        std::span<const std::string> panels() const noexcept override { return m_panels; }
        std::string file_name() const override { return title(); }
        void process( const editor::editor_frame& ) override {}

        void edit( std::string next )
        {
            change( std::move( next ), "直す" );
            history().update( false );   // 毎フレームの終わりと同じ
        }

        int changes = 0;          // text_changed() の数
        int failures = 0;         // read_failed() の数
        int saves = 0;            // after_save() の数
        bool exists() const noexcept { return on_disk(); }

    private:
        void text_changed() override { ++changes; }
        bool read_failed( std::string_view ) override
        {
            ++failures;
            if( !m_empty_when_missing )
            {
                return false;
            }
            clear_text();
            return true;
        }
        void after_save() override { ++saves; }

        bool m_empty_when_missing;
        std::vector<std::string> m_panels{ "doc.1" };
    };
}

TEST_CASE( "watched_file: 覚えた更新の時刻と比べる(無いファイルは時刻 {}。並べたものは == で比べる)" )
{
    test::temp_folder folder;
    const std::filesystem::path file = folder.path() / "a.txt";
    CHECK( editor::file_time( file ) == std::filesystem::file_time_type{} );   // 無い

    editor::watched_file missing( file );
    CHECK_FALSE( missing.changed() );
    write( file, "a" );
    CHECK( missing.changed() );   // できた
    CHECK( missing.refresh() );
    CHECK_FALSE( missing.refresh() );   // 覚え直した
    CHECK( missing.time() == editor::file_time( file ) );

    editor::watched_file w( file );
    CHECK( w == missing );
    touch( file, 5 );
    CHECK( w.changed() );
    CHECK( w == missing );   // 覚えた時刻は同じ
    w.seen();
    CHECK_FALSE( w.changed() );
    CHECK_FALSE( w == missing );

    w.move_to( folder.path() / "b.txt" );   // 名前だけ変わる
    CHECK( w.path() == folder.path() / "b.txt" );
    CHECK( w.changed() );   // b.txt は無い
}

TEST_CASE( "poll_timer: 間隔ごとに 1 回 due() が true(数え直す)" )
{
    editor::poll_timer timer;
    CHECK_FALSE( timer.due( 0.3f ) );
    CHECK( timer.due( 0.3f ) );   // 0.6 秒
    CHECK_FALSE( timer.due( 0.4f ) );
    CHECK( timer.due( 0.1f ) );
    CHECK_FALSE( timer.due( 1.0f, 2.0f ) );
    CHECK( timer.due( 1.0f, 2.0f ) );
}

TEST_CASE( "text_file_document: 開く・直す・元に戻す・保存(変換を頼む)・外で書き換えたら直していない間だけ読み直す" )
{
    test::temp_folder folder;
    const std::filesystem::path file = folder.path() / "a.txt";
    write( file, "1" );
    std::vector<std::filesystem::path> cooked;
    line_document d( file, [ & ]( const std::filesystem::path& p ) {
        cooked.push_back( p );
        return true;
    }, false );
    CHECK( d.text() == "1" );
    CHECK( d.title() == "a.txt" );
    CHECK( d.changes == 1 );
    CHECK( d.exists() );
    CHECK_FALSE( d.modified() );
    CHECK_FALSE( d.can_save() );

    d.edit( "2" );
    CHECK( d.modified() );
    CHECK( d.changes == 2 );
    REQUIRE( d.history().can_undo() );
    d.history().undo();
    CHECK( d.text() == "1" );
    CHECK_FALSE( d.modified() );
    d.history().redo();
    CHECK( d.text() == "2" );

    REQUIRE( d.save() );
    CHECK( read_text( file ) == "2" );
    CHECK_FALSE( d.modified() );
    CHECK( d.saves == 1 );
    REQUIRE( cooked.size() == 1 );
    CHECK( cooked.front() == file );
    d.update( 0.6f );
    CHECK( d.text() == "2" );   // 自分で書いたものは読み直さない
    CHECK( d.changes == 4 );   // 開く・直す・元に戻す・やり直す

    // 外で書き換えた: 0.5 秒ごとに見て読み直す(履歴は捨てる)
    write( file, "3" );
    touch( file, 5 );
    d.update( 0.1f );
    CHECK( d.text() == "2" );
    d.update( 0.5f );
    CHECK( d.text() == "3" );
    CHECK_FALSE( d.history().can_undo() );

    // 直している間は読み直さない。revert() で読み直す
    d.edit( "4" );
    write( file, "5" );
    touch( file, 10 );
    d.update( 0.6f );
    CHECK( d.text() == "4" );
    d.revert();
    CHECK( d.text() == "5" );
    CHECK_FALSE( d.modified() );
    CHECK_FALSE( d.history().can_undo() );
}

TEST_CASE( "text_file_document: 読めなければ read_failed()(文字はそのままか、空で開く)。動いたファイルに付いていく" )
{
    test::temp_folder folder;
    const std::filesystem::path file = folder.path() / "missing.txt";
    {
        line_document keep( file, {}, false );
        CHECK( keep.failures == 1 );
        CHECK( keep.changes == 0 );
        CHECK_FALSE( keep.exists() );
    }

    line_document d( file, {}, true );
    CHECK( d.failures == 1 );
    CHECK( d.changes == 1 );   // 空で開いた
    CHECK( d.text().empty() );
    CHECK_FALSE( d.exists() );
    d.edit( "a" );
    REQUIRE( d.save() );   // 保存で作る
    CHECK( d.exists() );
    CHECK( read_text( file ) == "a" );

    const std::filesystem::path moved = folder.path() / "moved.txt";
    std::filesystem::rename( file, moved );
    d.file_moved( moved );
    CHECK( d.file() == moved );
    d.update( 0.6f );
    CHECK( d.failures == 1 );   // 動いた先を見る(時刻は同じなので読み直さない)
    write( moved, "b" );
    touch( moved, 5 );
    d.update( 0.6f );
    CHECK( d.text() == "b" );
}
