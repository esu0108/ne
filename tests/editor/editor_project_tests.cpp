// editor_project.txt(CMake の ne_deploy_editor() が書く)を読む

#include "editor/editor_project.h"

#include "ne/core/utf8.h"
#include "support/temp_folder.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>

using namespace ne;

TEST_CASE( "read_editor_project: source_assets= と code=(何行でも。CRLF も)。知らないキーと空の値は読み飛ばす。ファイルが無ければ空" )
{
    const test::temp_folder folder( "editor_project" );
    const std::filesystem::path file = folder / "ne_editor_project.txt";
    std::ofstream( file, std::ios::binary ) << "source_assets=C:/game/assets\r\n"
                                               "code=C:/game/src\r\n"
                                               "other=1\n"
                                               "code=\n"
                                               "code=C:/game/ゲーム\n";
    const editor::editor_project opened_project = editor::read_editor_project( file );
    CHECK( opened_project.source_assets == utf8_to_path( "C:/game/assets" ) );
    REQUIRE( opened_project.code_folders.size() == 2 );
    CHECK( opened_project.code_folders[ 0 ] == utf8_to_path( "C:/game/src" ) );
    CHECK( opened_project.code_folders[ 1 ] == utf8_to_path( "C:/game/ゲーム" ) );
    std::filesystem::remove( file );

    const editor::editor_project none = editor::read_editor_project( file );
    CHECK( none.source_assets.empty() );
    CHECK( none.code_folders.empty() );
}
