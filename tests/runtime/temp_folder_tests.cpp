// テストの一時フォルダ(support/temp_folder.h): 一意の名前、作るときに空、壊すときに消す、消すのは例外を投げない

#include "ne/core/utf8.h"
#include "support/temp_folder.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>

using namespace ne;

TEST_CASE( "test::temp_folder: 同じマーカーでも別のフォルダ。空で作り、壊すと中身ごと消える" )
{
    std::filesystem::path kept;
    {
        const test::temp_folder a( "same" );
        const test::temp_folder b( "same" );
        CHECK( a.path() != b.path() );
        CHECK( std::filesystem::is_directory( a.path() ) );
        CHECK( std::filesystem::is_empty( a.path() ) );
        CHECK( path_to_utf8( a.path().filename() ).starts_with( "ne_same_" ) );
        CHECK( ( a / "x.txt" ) == a.path() / "x.txt" );
        std::filesystem::create_directories( a / "sub" );
        std::ofstream( a / "sub" / "x.txt" ) << "x";
        kept = a.path();
    }
    CHECK_FALSE( std::filesystem::exists( kept ) );
}

TEST_CASE( "test::remove_folder: 無いフォルダは true、例外を投げない" )
{
    const test::temp_folder folder( "remove" );
    std::filesystem::create_directories( folder / "a" / "b" );
    CHECK( test::remove_folder( folder / "a" ) );
    CHECK_FALSE( std::filesystem::exists( folder / "a" ) );
    CHECK( test::remove_folder( folder / "none" ) );
}
