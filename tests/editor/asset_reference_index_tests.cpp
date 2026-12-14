// asset_reference_index: ゲームのコードの中のアセットの名前の索引(変わったファイルだけ読み直す)

#include "editor/asset_reference_index.h"

#include "ne/core/utf8.h"
#include "support/temp_folder.h"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <vector>

using namespace ne;

namespace
{
    void write( const std::filesystem::path& file, std::string_view text )
    {
        std::filesystem::create_directories( file.parent_path() );
        std::ofstream( file, std::ios::binary ) << text;
    }

    std::vector<std::string> listed( editor::asset_reference_index& index, const std::filesystem::path& root )
    {
        std::vector<std::string> out;
        for( const asset::asset_reference& r : index.references() )
        {
            out.push_back( std::format( "{}({}):{}", path_to_generic_utf8( r.file.lexically_relative( root ) ), r.line, r.name ) );
        }
        return out;
    }
}

TEST_CASE( "asset_reference_index: find_asset_references() と同じ順。変わったファイル・新しいファイルだけ読み直し、消えたものは忘れる" )
{
    const test::temp_folder temp( "asset_reference_index" );
    const std::filesystem::path& root = temp.path();
    write( root / "a.cpp", "load( \"models/cube.gltf\" );\n" );
    write( root / "sub" / "b.h", "\n\"ui/main.nui\"\n" );
    write( root / "notes.txt", "\"models/notes.gltf\"\n" );

    editor::asset_reference_index index( { root } );
    CHECK( listed( index, root ) == std::vector<std::string>{ "a.cpp(1):models/cube.gltf", "sub/b.h(2):ui/main.nui" } );
    CHECK( index.reads() == 2 );
    CHECK( listed( index, root ).size() == 2 );
    CHECK( index.reads() == 2 );   // 変わっていなければ読まない

    write( root / "a.cpp", "load( \"models/sphere.gltf\" );\n" );
    std::filesystem::last_write_time( root / "a.cpp", std::filesystem::file_time_type::clock::now() + std::chrono::seconds( 5 ) );
    write( root / "c.cpp", "\"scenes/main.nscene\"\n" );
    std::filesystem::remove( root / "sub" / "b.h" );
    CHECK( listed( index, root ) == std::vector<std::string>{ "a.cpp(1):models/sphere.gltf", "c.cpp(1):scenes/main.nscene" } );
    CHECK( index.reads() == 4 );   // a.cpp と c.cpp

    const std::vector<std::filesystem::path> folders{ root };
    const std::vector<asset::asset_reference> direct = asset::find_asset_references( folders );
    const std::vector<asset::asset_reference> cached = index.references();
    REQUIRE( direct.size() == cached.size() );
    for( std::size_t i = 0; i < direct.size(); ++i )
    {
        CHECK( direct[ i ].file == cached[ i ].file );
        CHECK( direct[ i ].line == cached[ i ].line );
        CHECK( direct[ i ].name == cached[ i ].name );
    }
}
