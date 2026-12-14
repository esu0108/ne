// asset::source_types(): ne_cook が変換できる元ファイルの拡張子と種類。拡張子は cmake/ne_assets.cmake の ne_asset_extensions()
// (ne_add_assets( … DIRECTORY ) が探す拡張子)と同じで、どれも cook_asset() が表の種類で変換する(メタファイルの種類が表のもの)

#include "ne/asset/meta_file.h"
#include "ne/asset/source_types.h"
#include "ne/cook/cook.h"
#include "support/read_file.h"
#include "support/temp_folder.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <set>
#include <string>

using namespace ne;

TEST_CASE( "asset::source_types: 拡張子は cmake の ne_asset_extensions() と同じ" )
{
    const std::string text = test::read_text( std::filesystem::path( NE_TEST_SOURCE_DIR ) / "cmake" / "ne_assets.cmake" );
    REQUIRE( !text.empty() );
    const std::size_t begin = text.find( "function( ne_asset_extensions out_var )" );
    REQUIRE( begin != std::string::npos );
    const std::size_t end = text.find( "PARENT_SCOPE", begin );
    REQUIRE( end != std::string::npos );

    std::set<std::string> in_cmake;
    std::string body = text.substr( begin, end - begin );
    body = std::regex_replace( body, std::regex( "#[^\n]*" ), "" );   // コメント
    const std::regex extension( R"(\.[a-z0-9]+)" );
    for( auto it = std::sregex_iterator( body.begin(), body.end(), extension ); it != std::sregex_iterator(); ++it )
    {
        in_cmake.insert( it->str() );
    }
    std::set<std::string> in_cook;
    for( const asset::source_type& t : asset::source_types() )
    {
        in_cook.insert( std::string( t.extension ) );
    }
    CHECK( in_cmake == in_cook );
}

TEST_CASE( "asset::source_types: どれも cook_asset() が表の種類で変換する(中身が空なら、その種類の読み込みのエラー。メタファイルの種類は表のもの)" )
{
    const test::temp_folder temp( "source_types" );
    const std::filesystem::path& root = temp.path();
    const cook::cook_options options{ .source_root = root, .output_dir = root / "out" };
    for( const asset::source_type& t : asset::source_types() )
    {
        CAPTURE( t.extension );
        const std::filesystem::path source = root / ( "empty" + std::string( t.extension ) );
        std::ofstream( source, std::ios::binary ).put( ' ' );
        const auto cooked = cook::cook_asset( source, options );
        if( !cooked )
        {
            CHECK( cooked.error().message.find( "変換できない種類" ) == std::string::npos );
        }
        const std::string meta_text = test::read_text( asset::meta_path_for( source ) );
        REQUIRE( !meta_text.empty() );
        const auto meta = asset::meta_file::parse( meta_text );
        REQUIRE( meta );
        CHECK( meta->type() == t.type );
    }
    const std::filesystem::path unknown = root / "notes.md";
    std::ofstream( unknown, std::ios::binary ).put( ' ' );
    const auto refused = cook::cook_asset( unknown, options );
    REQUIRE_FALSE( refused );
    CHECK( refused.error().message.find( "変換できない種類" ) != std::string::npos );
}
