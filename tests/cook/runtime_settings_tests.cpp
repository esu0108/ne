// ランタイム設定(ne/asset/runtime_settings_file.h・ne/app/runtime_settings.h): 読み書き、変換、ゲームが読むパイプライン

#include "support/test_assets.h"

#include "ne/app/pipeline_file.h"
#include "ne/app/runtime_settings.h"
#include "ne/asset/runtime_settings_file.h"
#include "ne/cook/cook.h"

#include <doctest/doctest.h>

#include <array>
#include <filesystem>
#include <format>
#include <fstream>

using namespace ne;

TEST_CASE( "asset::runtime_settings: 書いて読むと同じ。書いていないキーは既定、書き間違いは行の番号を添えて失敗" )
{
    const asset::runtime_settings settings{ .pipeline = guid{ 1, 2 }, .input = guid{ 1, 3 } };
    const std::string text = asset::serialize_runtime_settings( settings );
    CHECK( text.starts_with( "# ne runtime settings\n" ) );
    const auto read = asset::parse_runtime_settings( text );
    REQUIRE( read );
    CHECK( read.value() == settings );

    CHECK( asset::serialize_runtime_settings( {} ) == "# ne runtime settings\n" );   // 無効な GUID は書かない
    const auto input_only = asset::parse_runtime_settings( std::format( "input = {}\n", guid{ 1, 3 }.to_string() ) );
    REQUIRE( input_only );
    CHECK( input_only->input == guid{ 1, 3 } );
    CHECK_FALSE( input_only->pipeline.valid() );
    const auto empty = asset::parse_runtime_settings( "# コメントだけ\n" );
    REQUIRE( empty );
    CHECK_FALSE( empty->pipeline.valid() );

    const auto unknown = asset::parse_runtime_settings( "\nscene = x\n" );
    REQUIRE_FALSE( unknown );
    CHECK( unknown.error().message.find( "2 行目" ) != std::string::npos );
    CHECK_FALSE( asset::parse_runtime_settings( "pipeline = nope\n" ) );
    const auto bad_input = asset::parse_runtime_settings( "input = nope\n" );
    REQUIRE_FALSE( bad_input );
    CHECK( bad_input.error().message.find( "input" ) != std::string::npos );
    CHECK_FALSE( asset::parse_runtime_settings( "pipeline\n" ) );
}

TEST_CASE( "app::load_runtime_pipeline: 変換したランタイム設定が指す .nrp の定義を読む。設定・パイプラインが無い・壊れていれば失敗" )
{
    const test::temp_folder sources;
    const test::temp_folder output;
    const guid pipeline_id{ 0, 77 };
    std::filesystem::create_directories( sources.path() / "pipelines" );
    const std::string pipeline_text = "opaque opaque ne.gbuffer\nlighting lighting ne.lighting\n";
    REQUIRE( app::write_pipeline_file( sources.path() / "pipelines" / "game.nrp", pipeline_text ) );
    std::ofstream( sources.path() / "pipelines" / "game.nrp.nmeta", std::ios::binary ) << "guid = " << pipeline_id.to_string() << "\ntype = render_pipeline\n";
    const std::filesystem::path settings_file = sources.path() / "runtime.nrs";
    std::ofstream( settings_file, std::ios::binary ) << asset::serialize_runtime_settings( { .pipeline = pipeline_id } );
    const cook::cook_options options{ .source_root = sources.path(), .output_dir = output.path() };
    const std::array<std::filesystem::path, 2> files = { sources.path() / "pipelines" / "game.nrp", settings_file };
    REQUIRE( cook::cook_assets( files, options ).failed == 0 );

    const auto settings = app::load_runtime_settings( output.path() );
    REQUIRE( settings );
    CHECK( settings->pipeline == pipeline_id );
    const auto pipeline = app::load_runtime_pipeline( output.path() );
    REQUIRE( pipeline );
    CHECK( pipeline.value() == pipeline_text );

    // 指すパイプラインが無い
    std::ofstream( settings_file, std::ios::binary ) << asset::serialize_runtime_settings( { .pipeline = guid{ 0, 78 } } );
    REQUIRE( cook::cook_assets( std::span( &settings_file, 1 ), options ).failed == 0 );
    CHECK_FALSE( app::load_runtime_pipeline( output.path() ) );
    // 設定が無い(標準のパイプラインを使う)
    std::ofstream( settings_file, std::ios::binary ) << asset::serialize_runtime_settings( {} );
    REQUIRE( cook::cook_assets( std::span( &settings_file, 1 ), options ).failed == 0 );
    CHECK_FALSE( app::load_runtime_pipeline( output.path() ) );
    // 書き間違いは変換で止める
    std::ofstream( settings_file, std::ios::binary ) << "pipeline = nope\n";
    CHECK( cook::cook_assets( std::span( &settings_file, 1 ), options ).failed == 1 );
    // 変換したものが無いフォルダ
    const test::temp_folder empty;
    CHECK_FALSE( app::load_runtime_settings( empty.path() ) );
}
