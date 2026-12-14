// 組み込みのスタイルシート(エンジンのウィジェット・ランチャー・テストと雛形の .nss)に知らせが 1 つも無いこと。
// ソースの R"nss( … )nss" を集めて読む(support/embedded_style_sheets.h)ので、シートを足しても一覧を直さなくてよい。
// エディタのシートは tests/editor/editor_style_sheets_tests.cpp(テーマの変数を前に付けて読む)

#include "ne/core/utf8.h"
#include "ne/ui/style_sheet.h"
#include "support/embedded_style_sheets.h"
#include "support/read_file.h"
#include "support/temp_folder.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace ne;

namespace
{
    const std::filesystem::path source_root = NE_TEST_SOURCE_DIR;

    // 読んで、知らせをすべて返す
    std::vector<std::string> messages_of( std::string_view sheet_text, std::string_view where )
    {
        ui::style_sheet sheet;
        return ui::parse_style_sheet( sheet_text, sheet, where ).messages;
    }
}

TEST_CASE( "組み込みのスタイルシート: エンジンのウィジェットとランチャーのシートに知らせが無く、R\"nss( で書いている" )
{
    std::size_t sheets = 0;
    for( const char* folder : { "engine/src/ui", "engine/src/app", "tools/launcher" } )
    {
        const test::embedded_style_sheet_scan scan = test::scan_embedded_style_sheets( source_root / folder );
        CHECK( scan.files > 0 );
        for( const std::string& where : scan.misnamed )
        {
            FAIL_CHECK( where << ": スタイルシートは R\"nss( … )nss\" で書く(このテストが集められるように)" );
        }
        for( const test::embedded_style_sheet& s : scan.sheets )
        {
            for( const std::string& message : messages_of( s.text, s.where ) )
            {
                FAIL_CHECK( message );
            }
        }
        sheets += scan.sheets.size();
    }
    // context_menu・dock_space・immediate・menu_bar・split_view・title_bar・widgets と、ランチャーの 2 つ
    CHECK( sheets >= 9 );
}

TEST_CASE( "組み込みのスタイルシート: テストと雛形の .nss のファイルに知らせが無い" )
{
    std::size_t files = 0;
    for( const std::filesystem::path& folder : { source_root / "tests/assets", source_root / "tools/project/templates" } )
    {
        for( const std::filesystem::path& file : test::style_sheet_files( folder ) )
        {
            const std::vector<std::byte> bytes = test::read_file( file );
            const std::string sheet_text( reinterpret_cast<const char*>( bytes.data() ), bytes.size() );
            for( const std::string& message : messages_of( sheet_text, path_to_generic_utf8( file.filename() ) ) )
            {
                FAIL_CHECK( message );
            }
            ++files;
        }
    }
    CHECK( files >= 2 );   // tests/assets/ui/inventory.nss と雛形の ui/main.nss
}

TEST_CASE( "組み込みのスタイルシートを集める: R\"nss( だけを集め、nss らしい別の区切りは知らせる" )
{
    const test::temp_folder folder( "embedded_nss" );
    {
        std::ofstream( folder / "a.cpp" ) << "auto s = R\"nss(\n.a { color: red; }\n)nss\";\n"
                                          << "auto m = R\"nui(<box class=\"a\"/>)nui\";\n"
                                          << "auto bad = R\"(\n.b { color: red; }\n)\";\n";
    }
    const test::embedded_style_sheet_scan scan = test::scan_embedded_style_sheets( folder.path() );
    REQUIRE( scan.sheets.size() == 1 );
    CHECK( scan.sheets[ 0 ].where == "a.cpp:1" );
    CHECK( scan.sheets[ 0 ].text == "\n.a { color: red; }\n" );
    REQUIRE( scan.misnamed.size() == 1 );
    CHECK( scan.misnamed[ 0 ] == "a.cpp:5" );
}
