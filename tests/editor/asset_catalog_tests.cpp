// アセットのパネルの一覧(engine/src/editor/asset_catalog.h)とアセットの名前(asset_path.h)、
// 一覧の GUID の表と、並びの行の表(asset_list_view.h の row_of())が変えたあとも合っていること

#include "editor/asset_catalog.h"
#include "editor/asset_list_view.h"
#include "editor/asset_path.h"
#include "ne/editor/editor_texts.h"
#include "support/ui_fixture.h"

#include <doctest/doctest.h>

#include <optional>
#include <span>
#include <string>
#include <vector>

using namespace ne;

namespace
{
    asset::asset_entry entry( std::string source, std::string type = "mesh", u64 low = 1 )
    {
        return asset::asset_entry{ .id = guid{ 7, low }, .type = std::move( type ), .path = "/cooked/x", .source = std::move( source ) };
    }

    std::vector<std::string> names( const editor::asset_catalog& catalog, std::string_view folder )
    {
        std::vector<std::string> out;
        if( const editor::asset_catalog::folder* f = catalog.find_folder( folder ) )
        {
            for( const std::string& child : f->children )
            {
                out.push_back( "[" + child + "]" );
            }
            for( const asset::asset_entry* e : f->entries )
            {
                out.push_back( e->source );
            }
        }
        return out;
    }
}

TEST_CASE( "asset_path: 親・名前・つなぐ・中か・置き換える・使える名前" )
{
    using namespace editor;
    CHECK( asset_path::parent( "a/b/c.png" ) == "a/b" );
    CHECK( asset_path::parent( "c.png" ).empty() );
    CHECK( asset_path::name( "a/b/c.png" ) == "c.png" );
    CHECK( asset_path::join( "", "c.png" ) == "c.png" );
    CHECK( asset_path::join( "a", "c.png" ) == "a/c.png" );
    CHECK( asset_path::is_inside( "a/b/c.png", "a" ) );
    CHECK( asset_path::is_inside( "a", "a" ) );
    CHECK( asset_path::is_inside( "a", "" ) );
    CHECK_FALSE( asset_path::is_inside( "ab/c.png", "a" ) );   // 名前の頭が同じだけ
    CHECK( asset_path::rebase( "a/b/c.png", "a", "x/y" ) == "x/y/b/c.png" );
    CHECK( asset_path::rebase( "a/c.png", "a", "" ) == "c.png" );
    CHECK( asset_path::rebase( "c.png", "", "a" ) == "a/c.png" );
    CHECK( asset_path::valid_name( "box.glb" ) );
    CHECK_FALSE( asset_path::valid_name( "" ) );
    CHECK_FALSE( asset_path::valid_name( ".." ) );
    CHECK_FALSE( asset_path::valid_name( "a/b" ) );
    CHECK_FALSE( asset_path::valid_name( "a:b" ) );
}

TEST_CASE( "asset_catalog: 足すと先祖のフォルダをつなぎ、名前の順に並べる。外すとポインタは外したものだけ無くなる" )
{
    editor::asset_catalog catalog;
    CHECK( catalog.empty() );
    const u64 start = catalog.revision();
    const asset::asset_entry& wood = catalog.add( entry( "textures/wood.png", "texture" ) );
    (void)catalog.add( entry( "textures/Logo.png", "texture" ) );
    (void)catalog.add( entry( "models/props/box.glb" ) );
    CHECK( catalog.revision() > start );
    CHECK_FALSE( catalog.empty() );
    CHECK( names( catalog, "" ) == std::vector<std::string>{ "[models]", "[textures]" } );
    CHECK( names( catalog, "models" ) == std::vector<std::string>{ "[models/props]" } );
    CHECK( names( catalog, "textures" ) == std::vector<std::string>{ "textures/Logo.png", "textures/wood.png" } );   // 大文字と小文字を区別しない
    CHECK( catalog.types() == std::vector<std::string>{ "mesh", "texture" } );
    CHECK( catalog.find( "textures/wood.png" ) == &wood );

    // 同じ名前は置き換える(ポインタは同じ)
    CHECK( &catalog.add( entry( "textures/wood.png", "texture", 9 ) ) == &wood );
    CHECK( wood.id == ( guid{ 7, 9 } ) );

    CHECK( catalog.remove( "textures/Logo.png" ) );
    CHECK_FALSE( catalog.remove( "textures/Logo.png" ) );
    CHECK( catalog.find( "textures/wood.png" ) == &wood );
    CHECK( names( catalog, "textures" ) == std::vector<std::string>{ "textures/wood.png" } );
    CHECK( catalog.entries_inside( "models" ).size() == 1 );
    CHECK( catalog.entries_inside( "" ).size() == 2 );
}

TEST_CASE( "asset_catalog: 動いた元ファイルを新しい名前へ。GUID は同じ。一覧に無いものは飛ばす" )
{
    editor::asset_catalog catalog;
    (void)catalog.add( entry( "models/box.glb", "mesh", 3 ) );
    catalog.apply( { { "models/box.glb", "props/crate.glb" }, { "models/box.bin", "props/crate.bin" } } );
    CHECK( catalog.find( "models/box.glb" ) == nullptr );
    const asset::asset_entry* moved = catalog.find( "props/crate.glb" );
    REQUIRE( moved != nullptr );
    CHECK( moved->id == ( guid{ 7, 3 } ) );
    CHECK( moved->path == std::filesystem::path( "/cooked/x" ) );   // 変換済みのファイルは次のビルドまで同じ
    CHECK( catalog.find( "props/crate.bin" ) == nullptr );
    CHECK( names( catalog, "" ) == std::vector<std::string>{ "[models]", "[props]" } );   // 空になったフォルダは残る
}

TEST_CASE( "asset_catalog: フォルダを足す・名前を変える(空の子フォルダも)・外す(中ごと)" )
{
    editor::asset_catalog catalog;
    catalog.add_folder( "a/empty" );
    (void)catalog.add( entry( "a/b/box.glb" ) );
    (void)catalog.add( entry( "ab/other.glb" ) );
    CHECK( catalog.has_folder( "a" ) );
    CHECK( names( catalog, "a" ) == std::vector<std::string>{ "[a/b]", "[a/empty]" } );

    catalog.move_folder( "a", "z", { { "a/b/box.glb", "z/b/box.glb" } } );
    CHECK_FALSE( catalog.has_folder( "a" ) );
    CHECK_FALSE( catalog.has_folder( "a/empty" ) );
    CHECK( catalog.has_folder( "z/empty" ) );
    CHECK( catalog.find( "z/b/box.glb" ) != nullptr );
    CHECK( names( catalog, "" ) == std::vector<std::string>{ "[ab]", "[z]" } );
    CHECK( catalog.find( "ab/other.glb" ) != nullptr );   // 名前の頭が同じだけのものは動かない

    catalog.remove_folder( "z" );
    CHECK_FALSE( catalog.has_folder( "z" ) );
    CHECK_FALSE( catalog.has_folder( "z/b" ) );
    CHECK( catalog.find( "z/b/box.glb" ) == nullptr );
    CHECK( names( catalog, "" ) == std::vector<std::string>{ "[ab]" } );
    catalog.remove_folder( "" );   // ルートは外さない
    CHECK( catalog.has_folder( "" ) );
}

TEST_CASE( "asset_catalog: GUID の表は足す・置き換える・外す・名前の変更・フォルダの移動と削除のあとも合う" )
{
    editor::asset_catalog catalog;
    const asset::asset_entry& box = catalog.add( entry( "a/box.glb", "mesh", 1 ) );
    (void)catalog.add( entry( "a/b/ball.glb", "mesh", 2 ) );
    CHECK( catalog.find_id( guid{ 7, 1 } ) == &box );
    CHECK( catalog.find_id( guid{ 7, 2 } ) == catalog.find( "a/b/ball.glb" ) );

    (void)catalog.add( entry( "a/box.glb", "mesh", 5 ) );   // 同じ名前で GUID が変わった
    CHECK( catalog.find_id( guid{ 7, 1 } ) == nullptr );
    CHECK( catalog.find_id( guid{ 7, 5 } ) == catalog.find( "a/box.glb" ) );

    catalog.apply( { { "a/box.glb", "c/crate.glb" } } );   // 名前の変更(動かす)
    CHECK( catalog.find_id( guid{ 7, 5 } ) == catalog.find( "c/crate.glb" ) );

    catalog.move_folder( "a", "z", { { "a/b/ball.glb", "z/b/ball.glb" } } );
    CHECK( catalog.find_id( guid{ 7, 2 } ) == catalog.find( "z/b/ball.glb" ) );
    CHECK( catalog.find_id( guid{ 7, 2 } ) != nullptr );

    catalog.remove_folder( "z" );
    CHECK( catalog.find_id( guid{ 7, 2 } ) == nullptr );
    CHECK( catalog.remove( "c/crate.glb" ) );
    CHECK( catalog.find_id( guid{ 7, 5 } ) == nullptr );
}

TEST_CASE( "asset_list_view: 行の表(row_of・selected)は一覧を足す・外す・名前の変更・移動のあとも並びと合う" )
{
    test::ui_fixture fixture( glm::vec2( 400.0f, 600.0f ) );
    editor::text_catalog texts;
    editor::add_editor_texts( texts );
    editor::asset_catalog catalog;
    (void)catalog.add( entry( "a/box.glb", "mesh", 1 ) );
    (void)catalog.add( entry( "a/ball.glb", "mesh", 2 ) );
    (void)catalog.add( entry( "top.png", "texture", 3 ) );
    editor::asset_list_view view( { .doc = fixture.doc, .input = fixture.input, .parent = fixture.doc.root(), .catalog = catalog, .texts = texts } );
    view.reveal( "a/box.glb" );
    view.set_type( "" );   // 並べ直す

    // 表で引いた行が、並びを順に探したものと同じ
    const auto check_rows = [ & ] {
        const std::span<const editor::asset_row> rows = view.rows();
        for( u32 i = 0; i < rows.size(); ++i )
        {
            const editor::asset_item item = rows[ i ].entry != nullptr ? editor::asset_item{ .path = rows[ i ].entry->source }
                                                                      : editor::asset_item{ .path = rows[ i ].folder, .folder = true };
            CHECK( view.row_of( item ) == std::optional<u32>( i ) );
        }
    };
    check_rows();
    REQUIRE( view.row_of( { .path = "a/box.glb" } ) );
    CHECK_FALSE( view.row_of( { .path = "a/box.glb", .folder = true } ) );   // フォルダとは別
    view.select_items( { { .path = "a/box.glb" } } );
    CHECK( view.selected() == view.row_of( { .path = "a/box.glb" } ) );

    (void)catalog.add( entry( "a/apple.glb", "mesh", 4 ) );   // 足す(前に並ぶ)
    view.refresh();
    check_rows();
    REQUIRE( view.row_of( { .path = "a/apple.glb" } ) );
    CHECK( view.selected() == view.row_of( { .path = "a/box.glb" } ) );

    CHECK( catalog.remove( "a/ball.glb" ) );   // 外す
    view.refresh();
    check_rows();
    CHECK_FALSE( view.row_of( { .path = "a/ball.glb" } ) );

    catalog.apply( { { "a/box.glb", "a/crate.glb" } } );   // 名前の変更
    view.refresh();
    check_rows();
    CHECK_FALSE( view.row_of( { .path = "a/box.glb" } ) );
    CHECK( view.row_of( { .path = "a/crate.glb" } ) );
    CHECK_FALSE( view.selected() );   // 選んでいたものは無くなった

    catalog.move_folder( "a", "m/a", { { "a/apple.glb", "m/a/apple.glb" }, { "a/crate.glb", "m/a/crate.glb" } } );   // 動かす
    view.reveal( "m/a/apple.glb" );
    view.refresh();
    check_rows();
    CHECK_FALSE( view.row_of( { .path = "a", .folder = true } ) );
    CHECK( view.row_of( { .path = "m/a", .folder = true } ) );
    CHECK( view.row_of( { .path = "m/a/apple.glb" } ) );

    view.set_query( "crate" );   // 検索の平らな並び
    check_rows();
    CHECK( view.rows().size() == 1 );
    CHECK_FALSE( view.row_of( { .path = "m/a/apple.glb" } ) );
}
