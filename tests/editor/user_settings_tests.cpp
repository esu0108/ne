// ツールの設定(ne/editor/user_settings.h): 読み書き、読めない値、知らないキー

#include "ne/core/utf8.h"
#include "ne/editor/user_settings.h"
#include "support/read_file.h"
#include "support/temp_folder.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>

using namespace ne;

namespace
{
    // 一時フォルダの下の、まだ無いフォルダの中の設定のファイル(保存はフォルダも作る)
    struct temp_file
    {
        test::temp_folder folder{ "user_settings" };
        std::filesystem::path path = folder / "ne" / "settings.txt";
        void write( std::string_view text ) const
        {
            std::filesystem::create_directories( path.parent_path() );
            std::ofstream( path, std::ios::binary ) << text;
        }
        std::string read() const { return test::read_text( path ); }
    };
}

TEST_CASE( "user_settings: 無いファイルは既定。書いて読むと同じ(フォルダも作る)" )
{
    temp_file file;
    const editor::user_settings defaults = editor::load_user_settings( file.path );
    CHECK( defaults.language.empty() );
    CHECK( defaults.ui_scale == 1.0f );
    CHECK( defaults.project_folder.empty() );
    CHECK_FALSE( defaults.assets_icons );
    CHECK( defaults.ide == editor::code_editor::visual_studio );
    CHECK( defaults.order == editor::project_order::recent );
    CHECK( defaults.preview_volume == 1.0f );
    CHECK_FALSE( defaults.preview_muted );

    editor::user_settings settings;
    settings.language = "en";
    settings.ui_scale = 1.25f;
    settings.project_folder = utf8_to_path( "C:/ゲーム/projects" );
    settings.assets_icons = true;
    settings.ide = editor::code_editor::vscode;
    settings.order = editor::project_order::name;
    settings.preview_volume = 0.25f;
    settings.preview_muted = true;
    REQUIRE( editor::save_user_settings( file.path, settings ) );
    const editor::user_settings loaded = editor::load_user_settings( file.path );
    CHECK( loaded.language == "en" );
    CHECK( loaded.ui_scale == 1.25f );
    CHECK( loaded.project_folder == utf8_to_path( "C:/ゲーム/projects" ).make_preferred() );
    CHECK( loaded.assets_icons );
    CHECK( loaded.ide == editor::code_editor::vscode );
    CHECK( loaded.order == editor::project_order::name );
    CHECK( loaded.preview_volume == 0.25f );
    CHECK( loaded.preview_muted );
    CHECK( file.read().find( "code_editor = vscode\n" ) != std::string::npos );
    CHECK( file.read().find( "ui_scale = 1.25\n" ) != std::string::npos );
    CHECK( file.read().find( "assets_view = icons\n" ) != std::string::npos );
}

TEST_CASE( "user_settings: 読めない値は既定にし、知らないキーは書き戻す" )
{
    temp_file file;
    file.write( "# コメント\n"
                "ui_scale = 3\n"
                "code_editor = notepad\n"
                "project_order = size\n"
                "preview_volume = 2\n"
                "preview_muted = maybe\n"
                "  language =  ja  \n"
                "theme = light\n"
                "garbage line\n" );
    editor::user_settings settings = editor::load_user_settings( file.path );
    CHECK( settings.ui_scale == 1.0f );
    CHECK( settings.ide == editor::code_editor::visual_studio );
    CHECK( settings.order == editor::project_order::recent );
    CHECK( settings.preview_volume == 1.0f );   // 0〜1 の外
    CHECK_FALSE( settings.preview_muted );
    CHECK( settings.language == "ja" );
    REQUIRE( settings.unknown.size() == 1 );
    CHECK( settings.unknown.front() == std::pair<std::string, std::string>{ "theme", "light" } );

    settings.ui_scale = 0.9f;
    REQUIRE( editor::save_user_settings( file.path, settings ) );
    const editor::user_settings again = editor::load_user_settings( file.path );
    CHECK( again.ui_scale == 0.9f );
    CHECK( again.unknown == settings.unknown );   // 新しいバージョンの設定を消さない
}

TEST_CASE( "user_settings: 使う UI の言語は設定、空なら OS の言語" )
{
    editor::user_settings settings;
    CHECK( editor::effective_language( settings, "ja-JP" ) == "ja-JP" );
    settings.language = "en";
    CHECK( editor::effective_language( settings, "ja-JP" ) == "en" );
}
