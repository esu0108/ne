// モデル(glTF・FBX)を 1 つのメッシュにする変換(tools/cook/src/cook_model.cpp)と、マテリアルのキー(ne/cook/model_folder.h)

#include "support/read_file.h"
#include "support/test_assets.h"

#include "model_import_util.h"
#include "model_importer.h"

#include "ne/asset/mesh_file.h"
#include "ne/asset/meta_file.h"
#include "ne/cook/cook.h"
#include "ne/cook/mesh_settings.h"
#include "ne/cook/model_folder.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <vector>

using namespace ne;

namespace
{
    // ルート(x = 1)の下に a(y = 2)・b(同じ立方体。回転、子は行列で書いたノード)、c(青い立方体。2 倍)、スポットライト、
    // 描けないメッシュ(点)。シーンに無いノードが別のメッシュを使う。マテリアルは cube・blue・unused
    const std::filesystem::path nodes_gltf = std::filesystem::path( NE_TEST_COOK_DATA ) / "nodes.gltf";
}

TEST_CASE( "import_model: ノードのトランスフォームを焼き込んだ 1 つのメッシュ。同じマテリアルは 1 つのサブメッシュ、スロットは使うものだけ" )
{
    std::vector<std::string> warnings;
    const log_subscription listen( [ & ]( log_level level, std::string_view text ) {
        if( level == log_level::warning )
        {
            warnings.emplace_back( text );
        }
    } );
    const auto model = cook::import_model( nodes_gltf, {} );
    REQUIRE( model );
    // 読み飛ばしたものは glTF・FBX と同じ書き方(model_import_util.h の warn_skipped())
    const std::string file = path_to_generic_utf8( nodes_gltf );
    CHECK( std::ranges::count( warnings, std::format( "{}: 光(KHR_lights_punctual)を 1 個読み飛ばしました(モデルは 1 つのメッシュです。光はシーンに置いてください)", file ) ) == 1 );
    CHECK( std::ranges::count( warnings, std::format( "{}: 三角形以外、または POSITION の無いプリミティブを 1 個読み飛ばしました", file ) ) == 1 );
    CHECK( model->material_names == std::vector<std::string>{ "cube", "blue", "unused" } );
    const cook::mesh_data& mesh = model->mesh;
    REQUIRE( mesh.parts.size() == 2 );   // a・b(と b の子は無い)の cube と、c の blue
    REQUIRE( mesh.material_count() == 2 );
    CHECK( mesh.material_source( 0 ) == 0 );
    CHECK( mesh.material_source( 1 ) == 1 );
    CHECK( mesh.parts[ 0 ].material_index == 0 );
    CHECK( mesh.parts[ 1 ].material_index == 1 );
    CHECK( mesh.parts[ 0 ].index_count == 2 * 36 );   // a と b の立方体をまとめた
    CHECK( mesh.parts[ 1 ].index_offset == mesh.parts[ 0 ].index_count );
    float max_x = -1e9f;
    float max_y = -1e9f;
    for( u32 v = 0; v < mesh.vertex_count(); ++v )
    {
        max_x = std::max( max_x, mesh.positions[ v * 3 ] );
        max_y = std::max( max_y, mesh.positions[ v * 3 + 1 ] );
    }
    CHECK( max_x == doctest::Approx( 2.0f ) );   // ルートの移動 1 + c の拡大 2 × 0.5
    CHECK( max_y == doctest::Approx( 2.5f ) );   // a の移動 2 + 0.5
}

TEST_CASE( "モデルの変換: モデルの GUID が 1 つのメッシュ(.nmesh)。スロットの名前はマテリアルのキー、既定のマテリアルはメタファイルの material.<キー>" )
{
    const test::temp_folder sources;
    const test::temp_folder output;
    const std::filesystem::path source = sources.path() / "nodes.gltf";
    std::filesystem::copy_file( nodes_gltf, source );
    const cook::cook_options options{ .source_root = sources.path(), .output_dir = output.path() };

    std::vector<std::string> warnings;
    const log_subscription listen( [ & ]( log_level level, std::string_view text ) {
        if( level == log_level::warning )
        {
            warnings.emplace_back( text );
        }
    } );
    const auto has_warning = [ & ]( std::string_view part ) {
        return std::ranges::any_of( warnings, [ & ]( const std::string& w ) { return w.find( part ) != std::string::npos; } );
    };
    REQUIRE( cook::cook_asset( source, options ) );   // メタファイルを作る
    // メタファイルに対応表が無い(取り込んでいない): 黙って既定のマテリアルにせず、警告する(使わないマテリアル unused は知らせない)
    CHECK( has_warning( "nodes.gltf: メタファイルに material.cube、material.blue がありません" ) );
    CHECK_FALSE( has_warning( "material.unused" ) );
    warnings.clear();
    const guid stone{ 7, 7 };
    {
        auto meta = asset::meta_file::load( asset::meta_path_for( source ) );
        REQUIRE( meta );
        asset::meta_file changed = meta.value();
        changed.set( "material.blue", stone.to_string() );   // 取り込みで作った .nmat(ne/cook/model_folder.h)
        std::ofstream( asset::meta_path_for( source ), std::ios::binary | std::ios::trunc ) << changed.serialize();
    }
    const auto cooked = cook::cook_asset( source, options );
    REQUIRE( cooked );
    CHECK_FALSE( cooked->skipped );   // 対応表が変わったので作り直す
    CHECK( has_warning( "nodes.gltf: メタファイルに material.cube がありません" ) );
    CHECK( cooked->type == "mesh" );
    CHECK( cooked->output_file.ends_with( ".nmesh" ) );
    CHECK( cooked->sub_assets.empty() );   // スキン・アニメーションが無い
    const std::vector<std::byte> bytes = test::read_file( output.path() / cooked->output_file );
    const auto view = asset::mesh_file_view::open( bytes );
    REQUIRE( view );
    CHECK( view->asset_guid() == cooked->id );
    CHECK( view->submeshes().size() == 2 );
    REQUIRE( view->material_slots().size() == 2 );
    CHECK( view->material_slot_name( 0 ) == "cube" );
    CHECK( view->material_slot_name( 1 ) == "blue" );
    CHECK_FALSE( view->material_slot_default( 0 ) );   // 対応表に無い: 既定のマテリアル
    CHECK( view->material_slot_default( 1 ) == stone );
    CHECK( view->info().mesh_bounds.aabb_max[ 0 ] == doctest::Approx( 2.0f ) );

    const auto again = cook::cook_asset( source, options );
    REQUIRE( again );
    CHECK( again->skipped );
    CHECK( again->type == "mesh" );
}

TEST_CASE( "warn_skipped・warn_found: 読み込みの知らせの書き方(0 個なら知らせない)" )
{
    std::vector<std::string> warnings;
    const log_subscription listen( [ & ]( log_level level, std::string_view text ) {
        if( level == log_level::warning )
        {
            warnings.emplace_back( text );
        }
    } );
    const std::filesystem::path path = "models/a.fbx";
    cook::warn_skipped( path, 0, "点と線の面" );
    cook::warn_found( path, 0, "スキンの重みの無い頂点" );
    CHECK( warnings.empty() );
    cook::warn_skipped( path, 2, "点と線の面" );
    cook::warn_found( path, 3, "スキンの重みの無い頂点", "(最初のジョイントに付けます)" );
    CHECK( warnings == std::vector<std::string>{ "models/a.fbx: 点と線の面を 2 個読み飛ばしました", "models/a.fbx: スキンの重みの無い頂点が 3 個あります(最初のジョイントに付けます)" } );
}

TEST_CASE( "モデルの変換: スキンのあるモデルと FBX も 1 つのメッシュ(スケルトン・アニメーションは子アセット)" )
{
    const test::temp_folder output;
    const cook::cook_options options{ .source_root = NE_TEST_COOK_DATA, .output_dir = output.path() };
    for( const char* file : { "skin.fbx", "plane.fbx" } )
    {
        CAPTURE( file );
        const auto cooked = cook::cook_asset( std::filesystem::path( NE_TEST_COOK_DATA ) / file, options );
        REQUIRE( cooked );
        CHECK( cooked->type == "mesh" );
        CHECK( std::ranges::count( cooked->sub_assets, std::string( "mesh" ), &cook::cooked_asset::type ) == 0 );
        const std::vector<std::byte> bytes = test::read_file( output.path() / cooked->output_file );
        const auto view = asset::mesh_file_view::open( bytes );
        REQUIRE( view );
        CHECK( view->asset_guid() == cooked->id );
    }
    const auto skin_probe = cook::probe_model( std::filesystem::path( NE_TEST_COOK_DATA ) / "skin.fbx" );
    REQUIRE( skin_probe );
    CHECK( skin_probe->skinned );
}
