// asset_import(外のファイルを取り込む)と、アセットのパネルの「インポート…」・エクスプローラーからのドロップ

#include "editor/asset_files.h"
#include "editor/asset_import.h"
#include "editor/asset_operations.h"
#include "editor/assets_panel.h"
#include "editor/editor_shell.h"
#include "ne/asset/asset_database.h"
#include "ne/asset/meta_file.h"
#include "ne/core/log.h"
#include "ne/editor/editor_texts.h"
#include "support/pointer_input.h"
#include "support/read_file.h"
#include "support/test_assets.h"
#include "support/ui_input.h"

#include <doctest/doctest.h>

#include <format>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::test;

namespace
{
    void write( const std::filesystem::path& path, std::string_view text )
    {
        std::filesystem::create_directories( path.parent_path() );
        std::ofstream out( path, std::ios::binary );
        out << text;
    }

    using test::read_text;

    asset::meta_file meta_of( const std::filesystem::path& file )
    {
        auto meta = asset::meta_file::parse( read_text( asset::meta_path_for( file ) ) );
        REQUIRE( meta );
        return meta.value();
    }

    // 画像 3 つ(外の画像・PNG でない data:・PNG でない bufferView)とマテリアル Box(外の画像)
    constexpr std::string_view box_gltf = R"({
  "asset": { "version": "2.0" },
  "buffers": [ { "uri": "box.bin", "byteLength": 4 } ],
  "bufferViews": [ { "buffer": 0, "byteLength": 4 } ],
  "images": [ { "uri": "textures/albedo%20map.png" }, { "uri": "data:image/png;base64,AAAA" }, { "bufferView": 0, "mimeType": "image/png" } ],
  "textures": [ { "source": 0 } ],
  "materials": [ { "name": "Box", "pbrMetallicRoughness": { "baseColorTexture": { "index": 0 } } } ]
})";

    // 外の置き場: box.gltf(外のファイル 2 つと、コピーしないメタファイル)、song.ogg、readme.txt
    void write_outside( const std::filesystem::path& outside )
    {
        write( outside / "box.gltf", box_gltf );
        write( outside / "box.bin", "1234" );
        write( outside / "textures" / "albedo map.png", "png!" );
        write( outside / "box.gltf.nmeta", "guid = 0123456789abcdef0123456789abcdef\ntype = model\n" );
        write( outside / "song.ogg", "OggS" );
        write( outside / "readme.txt", "hi" );
    }
}

TEST_CASE( "import_asset_file: コピーして新しいメタファイルを書く。モデルは cook::import_model()(フォルダ・Textures/・Materials/)。同じ名前があれば (2)" )
{
    temp_folder outside;
    temp_folder root;
    write_outside( outside.path() );

    auto first = editor::import_asset_file( root.path(), "models", outside.path() / "box.gltf" );
    REQUIRE( first );
    CHECK( first.value().entry.source == "models/box/box.gltf" );
    CHECK( first.value().entry.type == "model" );   // 変換するまでは元ファイルの種類(変換するとメッシュ)
    CHECK( first.value().files == std::vector<std::string>{ "models/box/box.gltf", "models/box/box.bin", "models/box/Textures/albedo map.png",
                                                            "models/box/Materials/Box.nmat" } );
    std::vector<std::string> created;
    for( const asset::asset_entry& e : first.value().created )
    {
        created.push_back( e.source );
    }
    CHECK( created == std::vector<std::string>{ "models/box/Textures/albedo map.png", "models/box/Materials/Box.nmat" } );
    CHECK( first.value().dependencies.size() == 3 );   // .gltf・.bin・画像
    CHECK( first.value().warnings.empty() );
    CHECK( read_text( root.path() / "models" / "box" / "Textures" / "albedo map.png" ) == "png!" );
    const asset::meta_file meta = meta_of( root.path() / "models" / "box" / "box.gltf" );
    CHECK( meta.id() == first.value().entry.id );
    CHECK( meta.id() != meta_of( outside.path() / "box.gltf" ).id() );   // 元のメタファイルはコピーしない(GUID が重ならない)
    CHECK( meta.get( "material.Box" ) == first.value().created[ 1 ].id.to_string() );

    // 2 回目: フォルダの名前は (2)
    auto second = editor::import_asset_file( root.path(), "models", outside.path() / "box.gltf" );
    REQUIRE( second );
    CHECK( second.value().entry.source == "models/box (2)/box.gltf" );
    CHECK( second.value().entry.id != first.value().entry.id );

    // 音は 1 つのファイル。ルートへ
    auto song = editor::import_asset_file( root.path(), "", outside.path() / "song.ogg" );
    REQUIRE( song );
    CHECK( song.value().entry.source == "song.ogg" );
    CHECK( song.value().entry.type == "sound" );
    CHECK( song.value().files == std::vector<std::string>{ "song.ogg" } );
    CHECK( song.value().created.empty() );
}

TEST_CASE( "import_asset_file: 取り込めないものは何もコピーしない(変換できない種類・フォルダ・無いファイル・.gltf の外のファイルが無い・置き場の外を指す)" )
{
    temp_folder outside;
    temp_folder root;
    write_outside( outside.path() );
    const auto error_of = [ & ]( std::string_view folder, const std::filesystem::path& file ) {
        auto r = editor::import_asset_file( root.path(), folder, file );
        REQUIRE_FALSE( r );
        return std::pair( editor::asset_file_error_of( r.error() ), r.error().message );
    };

    CHECK( error_of( "", outside.path() / "readme.txt" ) == std::pair( editor::asset_file_error::unsupported, std::string( "readme.txt" ) ) );
    CHECK( error_of( "", outside.path() / "textures" ).first == editor::asset_file_error::unsupported );
    CHECK( error_of( "", outside.path() / "nothing.glb" ).first == editor::asset_file_error::missing );
    CHECK( editor::asset_file_error_of( editor::import_asset_file( {}, "", outside.path() / "song.ogg" ).error() ) ==
           editor::asset_file_error::no_source_root );

    // モデルの失敗は理由の文(cook::import_model())
    write( outside.path() / "lost.gltf", R"({ "asset": { "version": "2.0" }, "buffers": [ { "uri": "lost.bin", "byteLength": 4 } ] })" );
    const auto lost = error_of( "", outside.path() / "lost.gltf" );
    CHECK( lost.first == editor::asset_file_error::unknown );
    CHECK( lost.second.find( "lost.bin" ) != std::string::npos );
    write( outside.path() / "far.gltf", R"({ "asset": { "version": "2.0" }, "buffers": [ { "uri": "../up.bin", "byteLength": 4 } ] })" );
    CHECK( error_of( "", outside.path() / "far.gltf" ).first == editor::asset_file_error::unknown );
    CHECK_FALSE( std::filesystem::exists( root.path() / "lost" ) );
    CHECK_FALSE( std::filesystem::exists( root.path() / "far" ) );
}

TEST_CASE( "assets_panel: 「インポート…」で選んだファイルと、エクスプローラーから落としたファイルを取り込んで選ぶ。元に戻すは 1 回" )
{
    temp_folder cooked;
    temp_folder project_folder;
    temp_folder outside;
    write_outside( outside.path() );
    const std::filesystem::path root = project_folder.path() / "assets";
    std::filesystem::create_directories( root / "models" );
    const std::string manifest = std::format( "{}\tmesh\tcrate.nmesh\tmodels/crate.glb\n", guid{ 9, 1 }.to_string() );
    cooked.write( "asset_manifest.txt", std::as_bytes( std::span( manifest ) ) );
    const asset::asset_database database = asset::asset_database::load( cooked.path() ).value();

    ui::text_system text;
    editor::text_catalog texts;
    editor::add_editor_texts( texts );
    fake_clipboard clipboard;
    editor::selection selected;
    std::vector<std::filesystem::path> chosen;
    std::vector<std::string> created;   // エディタはこれを変換する(asset_cooker)
    int dialogs = 0;
    auto shell = std::make_unique<editor::editor_shell>( text, texts, std::filesystem::path() );
    auto panel = std::make_unique<editor::assets_panel>( editor::assets_context{ .doc = shell->doc(),
                                                                                 .input = shell->input(),
                                                                                 .root = shell->root(),
                                                                                 .content = shell->panel_content( editor::panels::assets ),
                                                                                 .texts = texts,
                                                                                 .assets = &database,
                                                                                 .clipboard = &clipboard,
                                                                                 .source_root = root,
                                                                                 .choose_imports =
                                                                                     [ & ] {
                                                                                         ++dialogs;
                                                                                         return chosen;
                                                                                     },
                                                                                 .cook = [ & ]( std::string_view source ) { created.emplace_back( source ); },
                                                                                 .trash_root = project_folder.path() / "trash" } );
    const auto frame = [ & ]( const platform::input_state& input ) {
        shell->begin_frame( input, 0.016f );
        panel->process( { .raw = input, .input = shell->layer_input(), .delta_time = 0.016f, .selected = selected } );
        shell->end_frame( glm::vec2( 1200.0f, 800.0f ), 1.0f, {} );
    };
    for( int i = 0; i < 3; ++i )
    {
        frame( at( glm::vec2( -10.0f ) ) );
    }
    shell->show_panel( editor::panels::assets );
    frame( at( glm::vec2( -10.0f ) ) );
    frame( at( glm::vec2( -10.0f ) ) );
    const auto row_of_folder = [ & ]( std::string_view folder ) -> glm::vec2 {
        for( u32 i = 0; i < panel->rows().size(); ++i )
        {
            if( panel->rows()[ i ].entry == nullptr && panel->rows()[ i ].folder == folder )
            {
                const ui::rect row = shell->doc().bounds( panel->row_node( i ) );
                return ( row.min + row.max ) * 0.5f;
            }
        }
        FAIL( "フォルダの行がありません" );
        return {};
    };
    const auto selected_source = [ & ] { return panel->selected() ? panel->rows()[ *panel->selected() ].entry->source : std::string(); };

    // フォルダ models の行で右クリック → インポート…(.gltf とその外のファイルを一緒に選んだ: .bin は黙って飛ばす。.gltf は models/box/ に)
    chosen = { outside.path() / "box.gltf", outside.path() / "box.bin", outside.path() / "song.ogg" };
    std::vector<std::string> warnings;
    {
        const log_subscription sub( [ & ]( log_level level, std::string_view message ) {
            if( level == log_level::warning )
            {
                warnings.emplace_back( message );
            }
        } );
        frame( right_click_at( row_of_folder( "models" ) ) );
        REQUIRE( panel->menu().is_open() );
        frame( at( glm::vec2( -10.0f ) ) );
        frame( at( glm::vec2( -10.0f ) ) );
        const ui::node item = menu_row_labeled( panel->menu(), 0, texts( "assets.import" ) );
        REQUIRE( item.valid() );
        frame( click_at( menu_row_center( panel->menu(), item ) ) );
    }
    CHECK( dialogs == 1 );
    CHECK( warnings.empty() );
    CHECK( std::filesystem::exists( root / "models" / "box" / "box.gltf" ) );
    CHECK( std::filesystem::exists( root / "models" / "box" / "box.bin" ) );
    CHECK( std::filesystem::exists( root / "models" / "song.ogg" ) );
    REQUIRE( panel->catalog().find( "models/box/box.gltf" ) != nullptr );
    CHECK( panel->catalog().find( "models/box/Materials/Box.nmat" ) != nullptr );   // 一緒に作ったものも一覧に
    CHECK( panel->catalog().find( "models/box/Textures/albedo map.png" ) != nullptr );
    CHECK( panel->catalog().find( "models/song.ogg" ) != nullptr );
    CHECK( selected_source() == "models/box/box.gltf" );
    CHECK( panel->history().undo_name() == texts.format( "assets.undo_import_many", 2 ) );
    CHECK( created == std::vector<std::string>{ "models/box/box.gltf", "models/box/Textures/albedo map.png", "models/box/Materials/Box.nmat",
                                                "models/song.ogg" } );

    // 変換し終えたものを映す(元ファイルが無いものは飛ばす。一緒に作ったものは元ファイルで確認する)
    const asset::asset_entry converted[] = {
        { .id = panel->catalog().find( "models/box/box.gltf" )->id, .type = "mesh", .path = "/cooked/box.nmesh", .source = "models/box/box.gltf" },
        { .id = guid{ 5, 5 }, .type = "texture", .path = "/cooked/albedo.ntex", .source = "models/box/box.gltf#albedo" },
        { .id = guid{ 6, 6 }, .type = "mesh", .path = "/cooked/gone.nmesh", .source = "models/gone.gltf" },
    };
    panel->cooked( converted );
    CHECK( panel->catalog().find( "models/box/box.gltf" )->path == std::filesystem::path( "/cooked/box.nmesh" ) );
    CHECK( panel->catalog().find( "models/box/box.gltf#albedo" ) != nullptr );
    CHECK( panel->catalog().find( "models/gone.gltf" ) == nullptr );
    CHECK( selected_source() == "models/box/box.gltf" );

    // 元に戻すと全部(コピーした .bin・画像・作ったマテリアルも)無くなり、やり直すと戻る
    panel->history().undo();
    CHECK_FALSE( std::filesystem::exists( root / "models" / "box" / "box.gltf" ) );
    CHECK_FALSE( std::filesystem::exists( root / "models" / "box" / "box.gltf.nmeta" ) );
    CHECK_FALSE( std::filesystem::exists( root / "models" / "box" / "box.bin" ) );
    CHECK_FALSE( std::filesystem::exists( root / "models" / "box" / "Textures" / "albedo map.png" ) );
    CHECK_FALSE( std::filesystem::exists( root / "models" / "box" / "Materials" / "Box.nmat.nmeta" ) );
    CHECK( panel->catalog().find( "models/box/box.gltf" ) == nullptr );
    CHECK( panel->catalog().find( "models/box/Materials/Box.nmat" ) == nullptr );
    panel->history().redo();
    CHECK( std::filesystem::exists( root / "models" / "box" / "Textures" / "albedo map.png" ) );
    CHECK( std::filesystem::exists( root / "models" / "box" / "Materials" / "Box.nmat.nmeta" ) );
    CHECK( panel->catalog().find( "models/box/box.gltf" ) != nullptr );
    frame( at( glm::vec2( -10.0f ) ) );

    // エクスプローラーから: models の行の上に落とす(取り込めないものはログに出して、ほかは取り込む)
    platform::input_state drop = at( glm::vec2( -10.0f ) );
    drop.file_drops.push_back( { .paths = { outside.path() / "readme.txt", outside.path() / "song.ogg" }, .position = row_of_folder( "models" ) } );
    warnings.clear();
    {
        const log_subscription sub( [ & ]( log_level level, std::string_view message ) {
            if( level == log_level::warning )
            {
                warnings.emplace_back( message );
            }
        } );
        frame( drop );
    }
    CHECK( std::filesystem::exists( root / "models" / "song (2).ogg" ) );
    REQUIRE( warnings.size() == 1 );
    CHECK( warnings[ 0 ] == texts.format( "assets.error_unsupported", "readme.txt" ) );
    CHECK( selected_source() == "models/song (2).ogg" );
    CHECK( panel->history().undo_name() == texts.format( "assets.undo_import", "models/song (2).ogg" ) );

    // パネルの外に落とすと今のフォルダ(選んでいるものの置き場: models)
    platform::input_state outside_drop = at( glm::vec2( -10.0f ) );
    outside_drop.file_drops.push_back( { .paths = { outside.path() / "song.ogg" }, .position = glm::vec2( -5.0f ) } );
    frame( outside_drop );
    CHECK( std::filesystem::exists( root / panel->current_folder() / "song (3).ogg" ) );
    panel.reset();
    shell.reset();
}

TEST_CASE( "guess_texture_usage: 名前の語(英数字の続き。大文字と小文字は区別しない)から用途を推測する" )
{
    using usage = asset::texture_format::usage;
    CHECK( editor::guess_texture_usage( "brick_Normal.png" ) == usage::normal );
    CHECK( editor::guess_texture_usage( "rock-n.jpg" ) == usage::normal );
    CHECK( editor::guess_texture_usage( "Helmet_metalRoughness.png" ) == usage::base_color );   // 1 つの語(metalroughness)
    CHECK( editor::guess_texture_usage( "helmet_roughness.png" ) == usage::orm );
    CHECK( editor::guess_texture_usage( "box ORM.tga" ) == usage::orm );
    CHECK( editor::guess_texture_usage( "lamp_emissive.png" ) == usage::emissive );
    CHECK( editor::guess_texture_usage( "uniform_color.png" ) == usage::base_color );   // 語の一部(orm)は数えない
    CHECK( editor::guess_texture_usage( "wall.png" ) == usage::base_color );
}

TEST_CASE( "import_asset_file: 画像は推測した用途をメタファイルに書く。asset_operations で用途を変えると書き換えて変換を頼む" )
{
    temp_folder outside;
    temp_folder project_folder;
    const std::filesystem::path root = project_folder.path() / "assets";
    std::filesystem::create_directories( root );
    write( outside.path() / "brick_normal.png", "png" );
    auto imported = editor::import_asset_file( root, "textures", outside.path() / "brick_normal.png" );
    REQUIRE( imported );
    CHECK( imported.value().entry.type == "texture" );
    const auto meta = asset::meta_file::load( root / "textures" / "brick_normal.png.nmeta" );
    REQUIRE( meta );
    CHECK( meta->get( "usage" ) == "normal" );

    editor::text_catalog texts;
    editor::add_editor_texts( texts );
    editor::asset_catalog catalog;
    (void)catalog.add( imported.value().entry );
    (void)catalog.add( { .id = guid{ 3, 3 }, .type = "texture", .source = "models/box.gltf#base_color.0" } );
    std::vector<std::string> cooked;
    editor::asset_operations ops( { .catalog = catalog, .texts = texts, .source_root = root, .cook = [ & ]( std::string_view s ) { cooked.emplace_back( s ); } } );
    using usage = asset::texture_format::usage;
    CHECK( ops.texture_usage( "textures/brick_normal.png" ) == usage::normal );
    CHECK( ops.set_texture_usage( "textures/brick_normal.png", usage::orm ) );
    CHECK( ops.texture_usage( "textures/brick_normal.png" ) == usage::orm );
    const auto changed = asset::meta_file::load( root / "textures" / "brick_normal.png.nmeta" );
    REQUIRE( changed );
    CHECK( changed->get( "usage" ) == "orm" );
    CHECK( changed->id() == imported.value().entry.id );   // GUID はそのまま
    CHECK( cooked == std::vector<std::string>{ "textures/brick_normal.png" } );
    CHECK_FALSE( ops.texture_usage( "models/box.gltf#base_color.0" ) );
    CHECK_FALSE( ops.set_texture_usage( "models/box.gltf#base_color.0", usage::normal ) );   // メタファイルの無い子アセット
    CHECK( cooked.size() == 1 );
}
