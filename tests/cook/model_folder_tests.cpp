// モデルの取り込みとモデルのフォルダ(ne/cook/model_folder.h): フォルダ・Textures/・Materials/・メタファイルの対応表

#include "support/read_file.h"
#include "support/test_assets.h"

#include "ne/asset/gltf_references.h"
#include "ne/asset/material_file.h"
#include "ne/asset/meta_file.h"
#include "ne/cook/cook.h"
#include "ne/cook/model_folder.h"
#include "ne/core/log.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace ne;

namespace
{
    const std::filesystem::path test_data = NE_TEST_COOK_DATA;

    // 2×2 の PNG
    constexpr unsigned char png[] = { 0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x02, 0x00,
                                      0x00, 0x00, 0x02, 0x08, 0x02, 0x00, 0x00, 0x00, 0xfd, 0xd4, 0x9a, 0x73, 0x00, 0x00, 0x00, 0x13, 0x49, 0x44, 0x41, 0x54, 0x78,
                                      0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0xc0, 0xf0, 0x1f, 0x8c, 0x18, 0xfe, 0x33, 0x00, 0x00, 0x1d, 0xf0, 0x03, 0xfd, 0xa6, 0x89, 0x13,
                                      0x00, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82 };

    void write( const std::filesystem::path& path, std::string_view text )
    {
        std::filesystem::create_directories( path.parent_path() );
        std::ofstream( path, std::ios::binary ) << text;
    }

    void write_png( const std::filesystem::path& path )
    {
        std::filesystem::create_directories( path.parent_path() );
        std::ofstream( path, std::ios::binary ).write( reinterpret_cast<const char*>( png ), sizeof( png ) );
    }

    using test::read_text;

    std::string base64( std::span<const unsigned char> bytes )
    {
        static constexpr char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string out;
        for( std::size_t i = 0; i < bytes.size(); i += 3 )
        {
            const u32 n = ( u32{ bytes[ i ] } << 16 ) | ( i + 1 < bytes.size() ? u32{ bytes[ i + 1 ] } << 8 : 0u ) | ( i + 2 < bytes.size() ? u32{ bytes[ i + 2 ] } : 0u );
            out += table[ ( n >> 18 ) & 63 ];
            out += table[ ( n >> 12 ) & 63 ];
            out += i + 1 < bytes.size() ? table[ ( n >> 6 ) & 63 ] : '=';
            out += i + 2 < bytes.size() ? table[ n & 63 ] : '=';
        }
        return out;
    }

    asset::meta_file meta_of( const std::filesystem::path& file )
    {
        auto meta = asset::meta_file::load( asset::meta_path_for( file ) );
        REQUIRE( meta );
        return meta.value();
    }

    asset::material_format::material material_of( const std::filesystem::path& file )
    {
        auto material = asset::parse_material( read_text( file ) );
        REQUIRE( material );
        return material.value();
    }

    bool has_warning( const cook::model_folder_changes& changes, std::string_view part )
    {
        return std::ranges::any_of( changes.warnings, [ & ]( const std::string& w ) { return w.find( part ) != std::string::npos; } );
    }

    // 外の置き場の box.gltf: 画像 5 つ(外・data:・bufferView・AO・使わないもの)、マテリアル 3 つ(Stone・Stone・無名)
    //   Stone   : ベースカラー 0(外)、法線 1(data:)、metallic-roughness 2(bufferView)と AO 3(別の画像)
    //   Stone   : ベースカラー 0
    //   (無名)  : 自己発光 2(ORM にも使っている画像)
    void write_box( const std::filesystem::path& outside )
    {
        const std::string data_uri = "data:image/png;base64," + base64( png );
        const std::string json = std::format( R"({{
  "asset": {{ "version": "2.0" }},
  "buffers": [ {{ "uri": "box.bin", "byteLength": {0} }} ],
  "bufferViews": [ {{ "buffer": 0, "byteOffset": 0, "byteLength": {0} }} ],
  "images": [ {{ "uri": "textures/albedo%20map.png" }}, {{ "uri": "{1}" }}, {{ "bufferView": 0, "mimeType": "image/png", "name": "packed" }},
              {{ "uri": "textures/ao.png" }}, {{ "uri": "unused.png" }} ],
  "textures": [ {{ "source": 0 }}, {{ "source": 1 }}, {{ "source": 2 }}, {{ "source": 3 }} ],
  "materials": [
    {{ "name": "Stone", "pbrMetallicRoughness": {{ "baseColorFactor": [ 0.5, 0.5, 0.5, 1 ], "baseColorTexture": {{ "index": 0 }},
       "metallicRoughnessTexture": {{ "index": 2 }} }}, "normalTexture": {{ "index": 1 }}, "occlusionTexture": {{ "index": 3 }} }},
    {{ "name": "Stone", "pbrMetallicRoughness": {{ "baseColorTexture": {{ "index": 0 }} }} }},
    {{ "pbrMetallicRoughness": {{ "metallicFactor": 0 }}, "emissiveFactor": [ 1, 1, 1 ], "emissiveTexture": {{ "index": 2 }} }}
  ]
}})",
                                              sizeof( png ), data_uri );
        write( outside / "box.gltf", json );
        std::filesystem::create_directories( outside );
        std::ofstream( outside / "box.bin", std::ios::binary ).write( reinterpret_cast<const char*>( png ), sizeof( png ) );
        write_png( outside / "textures" / "albedo map.png" );
        write_png( outside / "textures" / "ao.png" );
        write_png( outside / "unused.png" );
        write( outside / "box.gltf.nmeta", "guid = 0123456789abcdef0123456789abcdef\ntype = model\n" );
    }

    // .glb: 画像 1 つ(bufferView、名前 skin)とマテリアル Body
    std::vector<char> make_glb()
    {
        std::string json = std::format( R"({{"asset":{{"version":"2.0"}},"buffers":[{{"byteLength":{0}}}],"bufferViews":[{{"buffer":0,"byteLength":{0}}}],)"
                                         R"("images":[{{"bufferView":0,"mimeType":"image/png","name":"skin"}}],"textures":[{{"source":0}}],)"
                                         R"("materials":[{{"name":"Body","pbrMetallicRoughness":{{"baseColorTexture":{{"index":0}}}}}}]}})",
                                         sizeof( png ) );
        while( json.size() % 4 != 0 )
        {
            json += ' ';
        }
        std::vector<char> bin( png, png + sizeof( png ) );
        while( bin.size() % 4 != 0 )
        {
            bin.push_back( 0 );
        }
        std::vector<char> out;
        const auto u32_le = [ & ]( u32 v ) {
            for( int i = 0; i < 4; ++i )
            {
                out.push_back( static_cast<char>( ( v >> ( 8 * i ) ) & 0xff ) );
            }
        };
        out.insert( out.end(), { 'g', 'l', 'T', 'F' } );
        u32_le( 2 );
        u32_le( static_cast<u32>( 12 + 8 + json.size() + 8 + bin.size() ) );
        u32_le( static_cast<u32>( json.size() ) );
        out.insert( out.end(), { 'J', 'S', 'O', 'N' } );
        out.insert( out.end(), json.begin(), json.end() );
        u32_le( static_cast<u32>( bin.size() ) );
        out.insert( out.end(), { 'B', 'I', 'N', '\0' } );
        out.insert( out.end(), bin.begin(), bin.end() );
        return out;
    }
}

TEST_SUITE( "cook.model_folder" )
{
    TEST_CASE( "import_model(.gltf): フォルダにモデルと .bin、画像は Textures/(uri を書き換える)、マテリアルは Materials/ とメタファイルの対応表" )
    {
        const test::temp_folder outside;
        const test::temp_folder root;
        write_box( outside.path() );

        auto imported = cook::import_model( root.path(), "models", outside.path() / "box.gltf" );
        REQUIRE( imported );
        const cook::model_folder_changes& changes = imported.value();
        const std::filesystem::path dir = root.path() / "models" / "box";
        CHECK( changes.model == "models/box/box.gltf" );
        REQUIRE( !changes.files.empty() );
        CHECK( changes.files.front() == "models/box/box.gltf" );
        for( const char* file : { "box.bin", "Textures/albedo map.png", "Textures/box_1.png", "Textures/packed.png", "Textures/ao.png", "Textures/unused.png",
                                  "Materials/Stone.nmat", "Materials/Stone_2.nmat", "Materials/material_2.nmat" } )
        {
            CAPTURE( file );
            CHECK( std::ranges::find( changes.files, std::string( "models/box/" ) + file ) != changes.files.end() );
            CHECK( std::filesystem::exists( dir / file ) );
        }
        CHECK( std::ranges::find( changes.used, outside.path() / "box.bin" ) != changes.used.end() );

        // .gltf の画像は Textures/ を指す(bufferView・data: も)
        const std::string gltf_text = read_text( dir / "box.gltf" );
        CHECK( asset::gltf_images( gltf_text ) == std::vector<std::string>{ "Textures/albedo map.png", "Textures/box_1.png", "Textures/packed.png",
                                                                      "Textures/ao.png", "Textures/unused.png" } );
        CHECK( asset::gltf_buffers( gltf_text ) == std::vector<std::string>{ "box.bin" } );

        // メタファイル: モデル(新しい GUID)・テクスチャ(用途)・マテリアル。項目は全部(変換待ち)
        const asset::meta_file model = meta_of( dir / "box.gltf" );
        CHECK( model.type() == "model" );
        CHECK( model.id() != meta_of( outside.path() / "box.gltf" ).id() );
        CHECK( meta_of( dir / "Textures" / "albedo map.png" ).get( "usage" ) == "base_color" );
        CHECK( meta_of( dir / "Textures" / "box_1.png" ).get( "usage" ) == "normal" );
        CHECK( meta_of( dir / "Textures" / "packed.png" ).get( "usage" ) == "orm" );   // 自己発光にも使うが最初の用途
        CHECK( meta_of( dir / "Textures" / "ao.png" ).get( "usage", "base_color" ) == "base_color" );   // 使わない画像もアセットに
        CHECK( changes.entries.size() == 1 + 5 + 3 );
        CHECK( std::ranges::all_of( changes.entries, []( const asset::asset_entry& e ) { return e.path.empty(); } ) );
        CHECK( std::ranges::count( changes.entries, std::string( "models/box/box.gltf" ), &asset::asset_entry::source ) == 1 );

        // マテリアル: 名前(重なれば _2、無ければ material_<番号>)。値とテクスチャの GUID
        const guid albedo = meta_of( dir / "Textures" / "albedo map.png" ).id();
        const guid normal = meta_of( dir / "Textures" / "box_1.png" ).id();
        const guid packed = meta_of( dir / "Textures" / "packed.png" ).id();
        CHECK( model.get( "material.Stone" ) == meta_of( dir / "Materials" / "Stone.nmat" ).id().to_string() );
        CHECK( model.get( "material.Stone_2" ) == meta_of( dir / "Materials" / "Stone_2.nmat" ).id().to_string() );
        CHECK( model.get( "material.material_2" ) == meta_of( dir / "Materials" / "material_2.nmat" ).id().to_string() );
        const asset::material_format::material stone = material_of( dir / "Materials" / "Stone.nmat" );
        CHECK( stone.base_color[ 0 ] == doctest::Approx( 0.5f ) );
        CHECK( stone.base_color_texture == albedo );
        CHECK( stone.normal_texture == normal );
        CHECK( stone.orm_texture == packed );
        CHECK_FALSE( stone.emissive_texture.valid() );
        CHECK( material_of( dir / "Materials" / "Stone_2.nmat" ).base_color_texture == albedo );
        const asset::material_format::material glow = material_of( dir / "Materials" / "material_2.nmat" );
        CHECK( glow.emissive_texture == packed );
        CHECK( glow.emissive[ 0 ] == doctest::Approx( 1.0f ) );

        CHECK( has_warning( changes, "AO は別の画像" ) );
        CHECK( has_warning( changes, "packed" ) );   // orm と emissive の両方に使っている

        // 2 回目は "box (2)"
        auto again = cook::import_model( root.path(), "models", outside.path() / "box.gltf" );
        REQUIRE( again );
        CHECK( again->model == "models/box (2)/box.gltf" );
        CHECK( meta_of( root.path() / "models" / "box (2)" / "box.gltf" ).id() != model.id() );
    }

    TEST_CASE( "update_model_folder: 足りないものだけ足す(書いてある対応表と .nmat は変えない。同じ名前の .nmat は使う)" )
    {
        const test::temp_folder outside;
        const test::temp_folder root;
        write_box( outside.path() );
        REQUIRE( cook::import_model( root.path(), "", outside.path() / "box.gltf" ) );
        const std::filesystem::path dir = root.path() / "box";

        auto same = cook::update_model_folder( root.path(), "box/box.gltf" );
        REQUIRE( same );
        CHECK( same->files.empty() );
        CHECK( same->entries.empty() );
        CHECK( same->warnings.empty() );   // 書かないマテリアルのことは知らせない

        // 人が直した .nmat はそのまま。対応表から消えたものは、同じ名前の .nmat の GUID で戻す
        write( dir / "Materials" / "Stone.nmat", "# ne material\nroughness = 0.25\n" );
        const std::string stone_2 = meta_of( dir / "box.gltf" ).get( "material.Stone_2" ).data();
        {
            std::string meta_text = read_text( asset::meta_path_for( dir / "box.gltf" ) );
            const std::size_t at = meta_text.find( "material.Stone_2" );
            meta_text.erase( at, meta_text.find( '\n', at ) - at + 1 );
            write( asset::meta_path_for( dir / "box.gltf" ), meta_text );
        }
        auto updated = cook::update_model_folder( root.path(), "box/box.gltf" );
        REQUIRE( updated );
        CHECK( updated->files.empty() );
        CHECK( updated->entries.empty() );
        CHECK( std::string( meta_of( dir / "box.gltf" ).get( "material.Stone_2" ) ) == stone_2 );
        CHECK( read_text( dir / "Materials" / "Stone.nmat" ) == "# ne material\nroughness = 0.25\n" );

        // .nmat ごと消したものは書き直す(使うテクスチャはある)
        std::filesystem::remove( dir / "Materials" / "material_2.nmat" );
        std::filesystem::remove( asset::meta_path_for( dir / "Materials" / "material_2.nmat" ) );
        {
            std::string meta_text = read_text( asset::meta_path_for( dir / "box.gltf" ) );
            const std::size_t at = meta_text.find( "material.material_2" );
            meta_text.erase( at, meta_text.find( '\n', at ) - at + 1 );
            write( asset::meta_path_for( dir / "box.gltf" ), meta_text );
        }
        auto rewritten = cook::update_model_folder( root.path(), "box/box.gltf" );
        REQUIRE( rewritten );
        CHECK( rewritten->files == std::vector<std::string>{ "box/Materials/material_2.nmat" } );
        REQUIRE( rewritten->entries.size() == 1 );
        CHECK( std::string( meta_of( dir / "box.gltf" ).get( "material.material_2" ) ) == rewritten->entries[ 0 ].id.to_string() );
        CHECK( material_of( dir / "Materials" / "material_2.nmat" ).emissive_texture == meta_of( dir / "Textures" / "packed.png" ).id() );

        CHECK_FALSE( cook::update_model_folder( root.path(), "box/none.gltf" ) );
    }

    TEST_CASE( "import_model(.glb): 埋め込みの画像を Textures/ に書き出す(.glb はそのままコピーする)" )
    {
        const test::temp_folder outside;
        const test::temp_folder root;
        const std::vector<char> glb = make_glb();
        std::filesystem::create_directories( outside.path() );
        std::ofstream( outside.path() / "hero.glb", std::ios::binary ).write( glb.data(), static_cast<std::streamsize>( glb.size() ) );

        auto imported = cook::import_model( root.path(), "chars", outside.path() / "hero.glb" );
        REQUIRE( imported );
        const std::filesystem::path dir = root.path() / "chars" / "hero";
        CHECK( imported->files.front() == "chars/hero/hero.glb" );
        CHECK( read_text( dir / "hero.glb" ) == std::string( glb.begin(), glb.end() ) );
        REQUIRE( std::filesystem::exists( dir / "Textures" / "skin.png" ) );
        CHECK( read_text( dir / "Textures" / "skin.png" ) == std::string( reinterpret_cast<const char*>( png ), sizeof( png ) ) );
        CHECK( material_of( dir / "Materials" / "Body.nmat" ).base_color_texture == meta_of( dir / "Textures" / "skin.png" ).id() );

        // 取り込み直しでは、書き出した画像を使う(書き直さない)
        auto again = cook::update_model_folder( root.path(), "chars/hero/hero.glb" );
        REQUIRE( again );
        CHECK( again->files.empty() );
    }

    TEST_CASE( "import_model(.fbx): 外の画像を Textures/ にコピーする(FBX は変えない)。マテリアルは名前で" )
    {
        // plane.fbx: Red(checker.png)と Blue(テクスチャなし)
        const test::temp_folder root;
        auto imported = cook::import_model( root.path(), "", test_data / "plane.fbx" );
        REQUIRE( imported );
        const std::filesystem::path dir = root.path() / "plane";
        CHECK( imported->model == "plane/plane.fbx" );
        CHECK( read_text( dir / "plane.fbx" ) == read_text( test_data / "plane.fbx" ) );
        REQUIRE( std::filesystem::exists( dir / "Textures" / "checker.png" ) );
        const guid checker = meta_of( dir / "Textures" / "checker.png" ).id();
        const auto red = material_of( dir / "Materials" / "Red.nmat" );
        const auto blue = material_of( dir / "Materials" / "Blue.nmat" );
        CHECK( red.base_color_texture == checker );
        CHECK_FALSE( blue.base_color_texture.valid() );
        CHECK( red.base_color[ 0 ] == doctest::Approx( 1.0f ) );
        CHECK( red.base_color[ 1 ] == doctest::Approx( 0.0f ) );
        CHECK( red.base_color[ 3 ] == 1.0f );
        CHECK( red.metallic == 0.0f );
        CHECK( red.alpha == asset::material_format::alpha_mode::opaque );
        CHECK( blue.base_color[ 2 ] == doctest::Approx( 1.0f ) );
        CHECK( blue.emissive[ 2 ] == doctest::Approx( 2.0f ) );
        CHECK( meta_of( dir / "plane.fbx" ).get( "material.Red" ) == meta_of( dir / "Materials" / "Red.nmat" ).id().to_string() );
    }

    TEST_CASE( "import_model: 取り込めなければ何も残さない(モデルでない・無い・.bin が無い・フォルダの外を指す・壊れた glTF)" )
    {
        const test::temp_folder outside;
        const test::temp_folder root;
        write( outside.path() / "readme.txt", "hi" );
        CHECK_FALSE( cook::import_model( root.path(), "", outside.path() / "readme.txt" ) );
        CHECK_FALSE( cook::import_model( root.path(), "", outside.path() / "none.gltf" ) );
        CHECK_FALSE( cook::import_model( {}, "", outside.path() / "readme.txt" ) );

        write( outside.path() / "lost.gltf", R"({ "asset": { "version": "2.0" }, "buffers": [ { "uri": "lost.bin", "byteLength": 4 } ] })" );
        const auto lost = cook::import_model( root.path(), "models", outside.path() / "lost.gltf" );
        REQUIRE_FALSE( lost );
        CHECK( lost.error().message.find( "lost.bin" ) != std::string::npos );
        write( outside.path() / "far.gltf", R"({ "asset": { "version": "2.0" }, "buffers": [ { "uri": "../far.bin", "byteLength": 4 } ] })" );
        CHECK_FALSE( cook::import_model( root.path(), "models", outside.path() / "far.gltf" ) );
        write( outside.path() / "broken.gltf", "{ broken" );
        CHECK_FALSE( cook::import_model( root.path(), "models", outside.path() / "broken.gltf" ) );
        CHECK( std::filesystem::is_empty( root.path() / "models" ) );
    }

    TEST_CASE( "マテリアルの知らせ: 値とテクスチャにできないものは取り込み(.nmat を書くとき)だけが知らせる。cook のログには出ない" )
    {
        // 板(morph_quad.gltf)に、シーンとクリアコートの両方・別の画像のシーンの粗さ・テクスチャごとに違う UV の変換のマテリアル Cloth
        std::string cloth = read_text( test_data / "morph_quad.gltf" );
        const std::size_t indices = cloth.find( "\"indices\": 3" );
        REQUIRE( indices != std::string::npos );
        cloth.insert( indices, "\"material\": 0, " );
        const std::size_t asset_key = cloth.find( "\"asset\": {" );
        REQUIRE( asset_key != std::string::npos );
        cloth.insert( asset_key, R"("extensionsUsed": [ "KHR_texture_transform", "KHR_materials_sheen", "KHR_materials_clearcoat" ],
            "images": [ { "uri": "a.png" }, { "uri": "b.png" } ], "textures": [ { "source": 0 }, { "source": 1 } ],
            "materials": [ { "name": "Cloth",
                "pbrMetallicRoughness": { "baseColorTexture": { "index": 0, "extensions": { "KHR_texture_transform": { "scale": [ 2, 2 ] } } } },
                "extensions": { "KHR_materials_sheen": { "sheenColorTexture": { "index": 0 }, "sheenRoughnessTexture": { "index": 1 } },
                                "KHR_materials_clearcoat": { "clearcoatFactor": 1 } } } ], )" );
        const test::temp_folder root;
        const test::temp_folder output;
        write( root.path() / "cloth.gltf", cloth );
        write_png( root.path() / "a.png" );
        write_png( root.path() / "b.png" );

        std::vector<std::string> logged;
        const log_subscription listen( [ & ]( log_level level, std::string_view text ) {
            if( level == log_level::warning )
            {
                logged.emplace_back( text );
            }
        } );
        const cook::cook_options options{ .source_root = root.path(), .output_dir = output.path() };
        REQUIRE( cook::cook_asset( root.path() / "cloth.gltf", options ) );
        const auto material_warning = []( const std::string& w ) {
            return w.find( "シーン" ) != std::string::npos || w.find( "UV の変換" ) != std::string::npos || w.find( "クリアコート" ) != std::string::npos;
        };
        CHECK_FALSE( std::ranges::any_of( logged, material_warning ) );
        CHECK( std::ranges::any_of( logged, []( const std::string& w ) { return w.find( "material.Cloth がありません" ) != std::string::npos; } ) );

        // 取り込み: マテリアルの名前(キー)を添えて warnings に返す(ログには書かない)
        logged.clear();
        auto updated = cook::update_model_folder( root.path(), "cloth.gltf" );
        REQUIRE( updated );
        CHECK_FALSE( std::ranges::any_of( logged, material_warning ) );
        CHECK( has_warning( updated.value(), "cloth.gltf: マテリアル Cloth: シーンとクリアコートの両方があります" ) );
        CHECK( has_warning( updated.value(), "cloth.gltf: マテリアル Cloth: シーンの粗さのテクスチャが色のテクスチャと別の画像です" ) );
        CHECK( has_warning( updated.value(), "cloth.gltf: マテリアル Cloth: テクスチャごとに UV の変換" ) );
        CHECK( std::filesystem::exists( root.path() / "Materials" / "Cloth.nmat" ) );

        // .nmat を書いた後は知らせない。cook はキーがあるので既定のマテリアルの警告も出さない
        auto again = cook::update_model_folder( root.path(), "cloth.gltf" );
        REQUIRE( again );
        CHECK( again->warnings.empty() );
        logged.clear();
        REQUIRE( cook::cook_asset( root.path() / "cloth.gltf", options ) );
        CHECK( logged.empty() );
    }

    TEST_CASE( "material_keys: 名前(無ければ material_<番号>。重なれば _2 …。= と # と制御文字は _、前後の空白は除く)" )
    {
        const std::string names[] = { "Stone", "", "Stone", " a=b#c ", "Stone_2", "x\ny" };
        CHECK( cook::material_keys( names ) == std::vector<std::string>{ "Stone", "material_1", "Stone_2", "a_b_c", "Stone_2_2", "x_y" } );
    }
}
