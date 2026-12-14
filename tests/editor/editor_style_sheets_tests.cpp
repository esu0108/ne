// エディタの組み込みのスタイルシートに知らせが 1 つも無いこと。
// engine/src/editor の R"nss( … )nss" を集め(support/embedded_style_sheets.h)、テーマの変数を前に付けて(editor::themed())読む。
// シートを足しても一覧を直さなくてよい。エンジン・ランチャーのシートは tests/runtime/builtin_style_sheets_tests.cpp

#include "editor/editor_theme.h"
#include "ne/ui/style_sheet.h"
#include "support/embedded_style_sheets.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <string>

using namespace ne;

TEST_CASE( "エディタのスタイルシート: どれにも知らせが無く、R\"nss( で書いている" )
{
    const test::embedded_style_sheet_scan scan = test::scan_embedded_style_sheets( std::filesystem::path( NE_TEST_SOURCE_DIR ) / "engine/src/editor" );
    for( const std::string& where : scan.misnamed )
    {
        FAIL_CHECK( where << ": スタイルシートは R\"nss( … )nss\" で書く(このテストが集められるように)" );
    }
    for( const test::embedded_style_sheet& s : scan.sheets )
    {
        ui::style_sheet sheet;
        for( const std::string& message : ui::parse_style_sheet( editor::themed( s.text ), sheet, s.where ).messages )
        {
            FAIL_CHECK( message );
        }
    }
    CHECK( scan.sheets.size() >= 30 );
}
