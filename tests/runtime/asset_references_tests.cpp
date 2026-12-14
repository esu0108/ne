// ne/asset/asset_references.h: コードの中のアセットの名前らしい文字列(ne_cook --check-references と、エディタが名前を変えたときに使う)

#include "ne/asset/asset_references.h"
#include "ne/asset/source_types.h"
#include "support/temp_folder.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace ne;

namespace
{
    std::vector<std::string> names( std::string_view code )
    {
        std::vector<std::string> out;
        for( const asset::asset_name_in_text& found : asset::find_asset_names( code ) )
        {
            out.push_back( std::to_string( found.line ) + ":" + found.name );
        }
        return out;
    }

    void write( const std::filesystem::path& file, std::string_view text )
    {
        std::filesystem::create_directories( file.parent_path() );
        std::ofstream( file, std::ios::binary ) << text;
    }
}

TEST_CASE( "find_asset_names: 元ファイルの拡張子で終わる文字列(行は 1 から。大文字の拡張子も)" )
{
    CHECK( names( "rt.find_asset( \"models/cube.gltf\" );\n"
                  "ui_screen::create( rt, \"ui/main.nui\", {} );\n"
                  "\n"
                  "constexpr const char* scene_file = \"scenes/Main.NSCENE\";" ) ==
           std::vector<std::string>{ "1:models/cube.gltf", "2:ui/main.nui", "4:scenes/Main.NSCENE" } );
}

TEST_CASE( "find_asset_names: 知らない拡張子・空白・エスケープ・拡張子だけ・フォルダの区切りで終わるものは数えない" )
{
    CHECK( names( "\"readme.md\" \"my model.gltf\" \"a\\\\b.gltf\" \".gltf\" \"models/.gltf\" \"cube.gltf/\" \"\" \"gltf\"" ).empty() );
}

TEST_CASE( "find_asset_names: コメント・文字のリテラル・生の文字列の中は数えない(行は数える)" )
{
    CHECK( names( "// \"old/cube.gltf\"\n"
                  "/* \"a.gltf\"\n"
                  "   \"b.gltf\" */ \"c.gltf\"\n"
                  "char q = '\"'; \"d.gltf\"\n"
                  "auto raw = R\"x(\n"
                  "\"e.gltf\" )\" )x\";\n"
                  "\"f.gltf\" u8\"g.gltf\"\n"
                  "auto url = \"http://x\"; // \"h.gltf\"\n" ) == std::vector<std::string>{ "3:c.gltf", "4:d.gltf", "7:f.gltf", "7:g.gltf" } );
}

TEST_CASE( "find_asset_names: 閉じていない文字列は行の終わりまで。行末の \\ で続く文字列の後も行を数える" )
{
    CHECK( names( "\"cube.gltf\n\"sky.hdr\"" ) == std::vector<std::string>{ "2:sky.hdr" } );
    CHECK( names( "\"long \\\ntext\" \"a.gltf\"\n\"b.gltf\"" ) == std::vector<std::string>{ "2:a.gltf", "3:b.gltf" } );
    CHECK( names( "x = \"\\" ).empty() );   // ファイルの終わりのエスケープ
}

TEST_CASE( "lower_extension / is_source_file / is_code_file" )
{
    CHECK( asset::lower_extension( "models/Cube.GLTF" ) == ".gltf" );
    CHECK( asset::lower_extension( "models/.gltf" ).empty() );
    CHECK( asset::lower_extension( "cube.gltf/" ).empty() );
    CHECK( asset::is_source_file( "ui/main.NUI" ) );
    CHECK_FALSE( asset::is_source_file( "readme.md" ) );
    CHECK_FALSE( asset::is_source_file( "gltf" ) );
    CHECK( asset::is_code_file( "src/Game.CPP" ) );
    CHECK( asset::is_code_file( "src/game.inl" ) );
    CHECK_FALSE( asset::is_code_file( "src/notes.txt" ) );
}

TEST_CASE( "code_files / find_asset_references / find_missing_asset_references: フォルダの下のコード(名前の順)と、置き場に無いもの" )
{
    const test::temp_folder temp( "asset_references" );
    const std::filesystem::path& root = temp.path();
    write( root / "code" / "game.cpp", "load( \"models/cube.gltf\" );\nload( \"models/gone.gltf\" );\n" );
    write( root / "code" / "sub" / "game.h", "inline constexpr auto scene = \"scenes/main.nscene\";\n" );
    write( root / "code" / "notes.txt", "\"models/notes.gltf\"\n" );   // コードではない
    write( root / "assets" / "models" / "cube.gltf", "" );
    write( root / "assets" / "scenes" / "main.nscene", "" );

    const std::vector<std::filesystem::path> folders{ root / "code" };
    CHECK( asset::code_files( folders ) == std::vector<std::filesystem::path>{ root / "code" / "game.cpp", root / "code" / "sub" / "game.h" } );
    const std::vector<asset::asset_reference> all = asset::find_asset_references( folders );
    REQUIRE( all.size() == 3 );
    CHECK( all[ 0 ].file == root / "code" / "game.cpp" );
    CHECK( all[ 0 ].name == "models/cube.gltf" );
    CHECK( all[ 1 ].line == 2 );
    CHECK( all[ 2 ].file == root / "code" / "sub" / "game.h" );

    const std::vector<asset::asset_reference> missing = asset::find_missing_asset_references( folders, root / "assets" );
    REQUIRE( missing.size() == 1 );
    CHECK( missing[ 0 ].name == "models/gone.gltf" );
    CHECK( missing[ 0 ].line == 2 );

    CHECK( asset::find_asset_references( std::vector<std::filesystem::path>{ root / "none" } ).empty() );   // 無いフォルダ
}
