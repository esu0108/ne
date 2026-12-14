// メッシュの変換の設定(tools/cook/include/ne/cook/mesh_settings.h)

#include "support/read_file.h"
#include "support/test_assets.h"

#include "model_importer.h"

#include "ne/asset/meta_file.h"
#include "ne/cook/mesh_settings.h"

#include <doctest/doctest.h>

#include <format>
#include <fstream>
#include <string>

using namespace ne;

namespace
{
    asset::meta_file meta_of( std::string_view keys )
    {
        auto parsed = asset::meta_file::parse( std::string( "guid = 04a370ef9945d67f245bbc2053bd9122\ntype = model\n" ) + std::string( keys ) );
        REQUIRE( parsed );
        return parsed.value();
    }
}

TEST_CASE( "mesh_settings: 無いキーは既定。範囲の外は収め、lightmap_uv の分からない値はエラー" )
{
    const auto defaults = cook::read_mesh_settings( meta_of( "" ) );
    REQUIRE( defaults );
    CHECK( defaults.value() == cook::mesh_settings{} );

    const auto read = cook::read_mesh_settings( meta_of( "optimize = false\nlod_count = 20\nlod_reduction = 0.01\nlightmap_uv = auto\nlightmap_resolution = 9000\n" ) );
    REQUIRE( read );
    CHECK_FALSE( read->optimize );
    CHECK( read->lod_count == cook::max_lod_count );
    CHECK( read->lod_reduction == doctest::Approx( cook::min_lod_reduction ) );
    CHECK( read->lightmap_uv == cook::lightmap_uv_mode::automatic );
    CHECK( read->lightmap_resolution == cook::max_lightmap_resolution );

    CHECK( cook::read_mesh_settings( meta_of( "lightmap_uv = source\n" ) )->lightmap_uv == cook::lightmap_uv_mode::source );
    CHECK( cook::read_mesh_settings( meta_of( "submesh_culling = maybe\n" ) ) );   // 使わなくなったキーは見ない
    CHECK_FALSE( cook::read_mesh_settings( meta_of( "lightmap_uv = sauce\n" ) ) );
}

TEST_CASE( "mesh_settings: 書くとほかのキーは残る。ライトマップのキーは作るときか、書いてあったときだけ" )
{
    asset::meta_file meta = meta_of( "scale = 2\n" );
    cook::write_mesh_settings( meta, { .optimize = false, .lod_count = 2, .lod_reduction = 0.25f } );
    CHECK( meta.get( "scale" ) == "2" );
    CHECK( meta.get( "optimize" ) == "false" );
    CHECK( meta.get( "lod_count" ) == "2" );
    CHECK( meta.get( "lod_reduction" ) == "0.25" );
    CHECK( meta.get( "lightmap_uv" ).empty() );
    CHECK( meta.get( "lightmap_resolution" ).empty() );

    cook::write_mesh_settings( meta, { .lightmap_uv = cook::lightmap_uv_mode::automatic, .lightmap_resolution = 512 } );
    CHECK( meta.get( "lightmap_uv" ) == "auto" );
    CHECK( meta.get( "lightmap_resolution" ) == "512" );
    cook::write_mesh_settings( meta, {} );   // やめても、書いてあったキーは none・auto(既定の値)にする
    CHECK( meta.get( "lightmap_uv" ) == "none" );
    const auto back = cook::read_mesh_settings( meta );
    REQUIRE( back );
    CHECK( back.value() == cook::mesh_settings{} );
}

TEST_CASE( "mesh_settings: meta_keys::all はすべてのキーを書き、読み直すと同じ値。editor. のキーは変換のキーから除く" )
{
    const cook::mesh_settings settings{ .lightmap_uv = cook::lightmap_uv_mode::none, .lightmap_resolution = 512 };
    asset::meta_file sparse = meta_of( "" );
    cook::write_mesh_settings( sparse, settings );
    CHECK( sparse.get( "lightmap_resolution" ).empty() );   // 作らないなら書かない
    asset::meta_file full = meta_of( "" );
    cook::write_mesh_settings( full, settings, asset::meta_keys::all );
    const auto read = cook::read_mesh_settings( full );
    REQUIRE( read );
    CHECK( read.value() == settings );

    const asset::meta_file with_editor = meta_of( "optimize = true\neditor.prefab_static = false\n" );
    CHECK( asset::meta_file::is_editor_key( "editor.prefab_static" ) );
    CHECK_FALSE( asset::meta_file::is_editor_key( "optimize" ) );
    const asset::meta_file cooked = with_editor.without_editor_keys();
    CHECK( cooked.get( "editor.prefab_static" ).empty() );
    CHECK( cooked.get( "optimize" ) == "true" );
    CHECK( cooked.id() == with_editor.id() );
    CHECK( meta_of( "optimize = true\n" ).serialize() == cooked.serialize() );
}

TEST_CASE( "probe_model: 2 つ目の UV とスキンがあるかを調べる。読めなければエラー" )
{
    const std::filesystem::path models = std::filesystem::path( NE_TEST_ASSETS ) / "models";
    const auto cube = cook::probe_model( models / "cube.gltf" );
    REQUIRE( cube );
    CHECK_FALSE( cube->second_uv );
    CHECK_FALSE( cube->skinned );

    std::string gltf_text = test::read_text( models / "cube.gltf" );
    const std::size_t uv = gltf_text.find( "\"TEXCOORD_0\": 2" );
    REQUIRE( uv != std::string::npos );
    gltf_text.insert( uv, "\"TEXCOORD_1\": 2, " );
    const test::temp_folder folder;
    std::ofstream( folder.path() / "cube.gltf", std::ios::binary ) << gltf_text;   // バッファは data URI(コピーするファイルは無い)
    const auto two = cook::probe_model( folder.path() / "cube.gltf" );
    REQUIRE( two );
    CHECK( two->second_uv );

    const auto skin = cook::probe_model( std::filesystem::path( NE_TEST_COOK_DATA ) / "skin.fbx" );
    REQUIRE( skin );
    CHECK( skin->skinned );
    CHECK_FALSE( cook::probe_model( std::filesystem::path( NE_TEST_COOK_DATA ) / "broken.fbx" ) );
}

TEST_CASE( "glTF: 必須の KHR_lights_punctual は開ける(光は読まない)。対応していない必須の拡張は名前を出して失敗する" )
{
    const std::filesystem::path cube = std::filesystem::path( NE_TEST_ASSETS ) / "models" / "cube.gltf";
    const std::string gltf_text = test::read_text( cube );
    const std::size_t open = gltf_text.find( '{' );
    REQUIRE( open != std::string::npos );
    const test::temp_folder folder;
    const auto write = [ & ]( std::string_view name, std::string_view required ) {
        std::string text = gltf_text;
        text.insert( open + 1, std::format( "\"extensionsUsed\": [ {0} ], \"extensionsRequired\": [ {0} ], ", required ) );
        std::ofstream( folder.path() / name, std::ios::binary ) << text;
        return folder.path() / name;
    };
    CHECK( cook::probe_model( write( "lights.gltf", "\"KHR_lights_punctual\", \"KHR_texture_transform\"" ) ) );
    const auto draco = cook::probe_model( write( "draco.gltf", "\"KHR_lights_punctual\", \"KHR_draco_mesh_compression\"" ) );
    REQUIRE_FALSE( draco );
    CHECK( draco.error().message.find( "KHR_draco_mesh_compression" ) != std::string::npos );
    CHECK( draco.error().message.find( "KHR_lights_punctual" ) == std::string::npos );
    const auto unknown = cook::probe_model( write( "unknown.gltf", "\"EXT_made_up\"" ) );
    REQUIRE_FALSE( unknown );
    CHECK( unknown.error().message.find( "EXT_made_up" ) != std::string::npos );
}

TEST_CASE( "glTF: KHR_texture_transform はマテリアルを使う頂点の UV に焼き込む(ライトマップの UV はそのまま)" )
{
    const std::filesystem::path cube = std::filesystem::path( NE_TEST_ASSETS ) / "models" / "cube.gltf";
    std::string gltf_text = test::read_text( cube );
    const auto original = cook::import_model( cube, {} );
    REQUIRE( original );

    // ベースカラーのテクスチャ(白い 2×2)を足し、アトラスの右上の 1/4 を使う変換を付ける
    static constexpr unsigned char png[] = { 0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00,
                                             0x02, 0x00, 0x00, 0x00, 0x02, 0x08, 0x02, 0x00, 0x00, 0x00, 0xfd, 0xd4, 0x9a, 0x73, 0x00, 0x00, 0x00, 0x13, 0x49,
                                             0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0xc0, 0xf0, 0x1f, 0x8c, 0x18, 0xfe, 0x33, 0x00, 0x00, 0x1d,
                                             0xf0, 0x03, 0xfd, 0xa6, 0x89, 0x13, 0x00, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82 };
    const test::temp_folder folder;
    std::ofstream( folder.path() / "white.png", std::ios::binary ).write( reinterpret_cast<const char*>( png ), sizeof( png ) );
    const std::size_t factor = gltf_text.find( "\"baseColorFactor\"" );
    REQUIRE( factor != std::string::npos );
    gltf_text.insert( factor, R"("baseColorTexture": { "index": 0, "extensions": { "KHR_texture_transform": { "offset": [ 0.5, 0.25 ], "scale": [ 0.5, 0.5 ] } } }, )" );
    gltf_text.insert( gltf_text.find( '{' ) + 1,
                 R"("extensionsUsed": [ "KHR_texture_transform" ], "textures": [ { "source": 0 } ], "images": [ { "uri": "white.png" } ], )" );
    std::ofstream( folder.path() / "atlas.gltf", std::ios::binary ) << gltf_text;

    const auto baked = cook::import_model( folder.path() / "atlas.gltf", {} );
    REQUIRE( baked );
    REQUIRE( baked->mesh.attributes.size() == original->mesh.attributes.size() );
    for( std::size_t v = 0; v < baked->mesh.attributes.size(); ++v )
    {
        const auto& before = original->mesh.attributes[ v ].uv;
        const auto& after = baked->mesh.attributes[ v ].uv;
        CHECK( after[ 0 ] == doctest::Approx( before[ 0 ] * 0.5f + 0.5f ) );
        CHECK( after[ 1 ] == doctest::Approx( before[ 1 ] * 0.5f + 0.25f ) );
    }
}
