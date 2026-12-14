// ne/asset/source_types.h(拡張子とアセットの種類)と ne/asset/meta_file.h(メタファイル)

#include "ne/app/pipeline_file.h"
#include "ne/asset/gltf_references.h"
#include "ne/asset/meta_file.h"
#include "ne/asset/source_types.h"
#include "ne/audio/sound.h"
#include "ne/render/environment.h"
#include "ne/render/light_probes.h"
#include "ne/render/material_assets.h"
#include "ne/scene/scene_file.h"
#include "ne/ui/font.h"
#include "support/test_assets.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

using namespace ne;

TEST_CASE( "asset::source_types: 拡張子は小文字で重ならない。種類は各部の定数と同じ。大文字の拡張子も引け、知らないものは無し" )
{
    std::set<std::string_view> extensions;
    std::set<std::string_view> types;
    for( const asset::source_type& t : asset::source_types() )
    {
        CAPTURE( t.extension );
        CHECK( extensions.insert( t.extension ).second );
        CHECK( asset::lower_extension( std::string( "a" ) + std::string( t.extension ) ) == t.extension );
        CHECK( asset::source_type_of( std::string( "a" ) + std::string( t.extension ) ) == t.type );
        types.insert( t.type );
    }
    // ne_core は各部を読めないので、種類は文字で持つ。読める所で定数と比べる(エディタの ui・style・input はエディタのテスト)
    for( const std::string_view type : { audio::sound::asset_type, ui::font::asset_type, render::gpu_environment::asset_type,
                                         scene::scene_document::asset_type, render::light_probe_data::asset_type, app::pipeline_asset_type,
                                         render::gpu_material::asset_type } )
    {
        CAPTURE( type );
        CHECK( types.contains( type ) );
    }
    CHECK( asset::source_type_of( "models/Box.GLB" ) == "model" );   // 変換するとメッシュ(mesh)
    CHECK( asset::source_type_of( "sky.EXR" ) == "environment" );
    CHECK_FALSE( asset::source_type_of( "readme.md" ) );
    CHECK_FALSE( asset::source_type_of( "models/.gltf" ) );
    CHECK( asset::is_source_file( "ui/main.nui" ) );
    CHECK_FALSE( asset::is_source_file( "ui/main.nui.nmeta" ) );
}

TEST_CASE( "asset::meta_file: 読む(コメント・空行・前後の空白を飛ばし、設定の順を保つ)、書く、書いたものを読み直すと同じ" )
{
    const guid id{ 0x0123456789abcdefull, 0xfedcba9876543210ull };
    const auto parsed = asset::meta_file::parse( "# コメント\n\n  guid = " + id.to_string() + "  \r\ntype = mesh\nscale = 2.5\noptimize = false\nname=a b\n" );
    REQUIRE( parsed );
    CHECK( parsed->id() == id );
    CHECK( parsed->type() == "mesh" );
    CHECK( parsed->get( "name" ) == "a b" );
    CHECK( parsed->get_float( "scale", 1.0f ) == 2.5f );
    CHECK_FALSE( parsed->get_bool( "optimize", true ) );
    CHECK( parsed->get( "missing", "x" ) == "x" );
    CHECK( parsed->get_float( "name", 3.0f ) == 3.0f );   // 数でなければ既定(警告)

    const std::string text = parsed->serialize();
    CHECK( text == "# ne asset meta (元ファイルと一緒にバージョン管理してください)\nguid = " + id.to_string() +
                       "\ntype = mesh\nscale = 2.5\noptimize = false\nname = a b\n" );
    const auto again = asset::meta_file::parse( text );
    REQUIRE( again );
    CHECK( again->serialize() == text );

    asset::meta_file meta = *again;
    CHECK_FALSE( meta.set_default( "scale", "1" ) );   // 既にある
    CHECK( meta.set_default( "quality", "high" ) );
    CHECK( meta.get( "scale" ) == "2.5" );
    CHECK( meta.get( "quality" ) == "high" );
}

TEST_CASE( "asset::meta_file: guid が無い・壊れている、= の無い行はエラー。パスは <元ファイル>.nmeta" )
{
    CHECK_FALSE( asset::meta_file::parse( "type = mesh\n" ) );
    CHECK_FALSE( asset::meta_file::parse( "guid = xyz\n" ) );
    const auto missing_equal = asset::meta_file::parse( "guid = " + guid{ 1, 2 }.to_string() + "\nbroken line\n" );
    REQUIRE_FALSE( missing_equal );
    CHECK( missing_equal.error().message.find( "2 行目" ) != std::string::npos );
    CHECK( asset::meta_path_for( "models/box.glb" ) == std::filesystem::path( "models/box.glb.nmeta" ) );
}

TEST_CASE( "asset::gltf_references: buffers と images の uri(% を戻す。data: と bufferView は除き、重なりは 1 つ)。画像だけも。読めなければ空" )
{
    constexpr std::string_view box = R"({
  "buffers": [ { "uri": "box.bin" } ],
  "images": [ { "uri": "textures/albedo%20map.png" }, { "uri": "data:image/png;base64,AAAA" }, { "bufferView": 0 }, { "uri": "box.bin" } ]
})";
    CHECK( asset::gltf_dependencies( box ) == std::vector<std::string>{ "box.bin", "textures/albedo map.png" } );
    CHECK( asset::gltf_images( box ) == std::vector<std::string>{ "textures/albedo map.png", "box.bin" } );
    CHECK( asset::gltf_dependencies( R"({ "images": [ { "uri": "%e3%81%82%zz.png" } ] })" ) == std::vector<std::string>{ "\xe3\x81\x82%zz.png" } );
    CHECK( asset::gltf_dependencies( "{ broken" ).empty() );
    CHECK( asset::gltf_dependencies( "[ 1, 2 ]" ).empty() );

    CHECK( asset::is_inside_relative( "textures/a.png" ) );
    for( const std::string_view uri : { "", "../a.png", "/a.png", "C:/a.png", "http://x/a.png", "a/./b.png", "a//b.png", "a\\b.png" } )
    {
        CAPTURE( uri );
        CHECK_FALSE( asset::is_inside_relative( uri ) );
    }
}

TEST_CASE( "asset::set_gltf_image_uris: 画像の uri を書き換える(% にする。bufferView・mimeType は消す。空は変えない)。読めなければ nullopt" )
{
    constexpr std::string_view box = R"({
  "asset": { "version": "2.0" },
  "buffers": [ { "uri": "box.bin" } ],
  "images": [ { "uri": "a.png", "name": "albedo" }, { "bufferView": 0, "mimeType": "image/png" }, { "uri": "keep.png" } ]
})";
    CHECK( asset::gltf_buffers( box ) == std::vector<std::string>{ "box.bin" } );
    const std::string uris[] = { "Textures/albedo map.png", "Textures/\xe3\x81\x82.png", "" };
    const auto written = asset::set_gltf_image_uris( box, uris );
    REQUIRE( written );
    CHECK( asset::gltf_images( *written ) == std::vector<std::string>{ "Textures/albedo map.png", "Textures/\xe3\x81\x82.png", "keep.png" } );
    CHECK( written->find( "albedo%20map.png" ) != std::string::npos );
    CHECK( written->find( "%E3%81%82.png" ) != std::string::npos );
    CHECK( written->find( "bufferView" ) == std::string::npos );
    CHECK( written->find( "mimeType" ) == std::string::npos );
    CHECK( written->find( "\"albedo\"" ) != std::string::npos );   // ほかの値は残す
    CHECK( asset::gltf_buffers( *written ) == std::vector<std::string>{ "box.bin" } );
    CHECK_FALSE( asset::set_gltf_image_uris( "{ broken", uris ) );
}

TEST_CASE( "meta_file::load: ファイルから読む。読めない・書き間違いはパスを付けたエラー" )
{
    const ne::test::temp_folder temp;
    const std::filesystem::path& folder = temp.path();
    const guid id{ 5, 6 };
    std::ofstream( folder / "a.png.nmeta", std::ios::binary ) << "guid = " << id.to_string() << "\ntype = texture\nusage = orm\n";
    std::ofstream( folder / "b.png.nmeta", std::ios::binary ) << "type = texture\n";
    const auto loaded = asset::meta_file::load( folder / "a.png.nmeta" );
    REQUIRE( loaded );
    CHECK( loaded->id() == id );
    CHECK( loaded->get( "usage" ) == "orm" );
    const auto broken = asset::meta_file::load( folder / "b.png.nmeta" );
    REQUIRE_FALSE( broken );
    CHECK( broken.error().message.find( "b.png.nmeta" ) != std::string::npos );
    CHECK_FALSE( asset::meta_file::load( folder / "missing.nmeta" ) );
}
