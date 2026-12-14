// アセットの操作の元に戻す・やり直す(engine/src/editor/asset_history.h・asset_operations.h)

#include "editor/asset_history.h"
#include "editor/asset_operations.h"
#include "editor/new_asset.h"
#include "ne/editor/editor_texts.h"
#include "support/read_file.h"
#include "support/test_assets.h"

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
    using test::read_text;

    void write( const std::filesystem::path& path, std::string_view text )
    {
        std::filesystem::create_directories( path.parent_path() );
        std::ofstream( path, std::ios::binary ) << text;
    }

    // 元ファイル・メタファイル・一覧の項目を作る
    asset::asset_entry make_asset( const std::filesystem::path& root, std::string source, std::string type, u64 low )
    {
        const asset::asset_entry e{ .id = guid{ 5, low }, .type = std::move( type ), .path = "/cooked", .source = std::move( source ) };
        write( root / e.source, "x" );
        write( root / ( e.source + ".nmeta" ), std::format( "guid = {}\n", e.id.to_string() ) );
        return e;
    }

    // エディタの代わり(開いているタブ)
    struct fake_workspace final : editor::asset_workspace
    {
        bool open_in_tab = false;   // pinned(): 付いていけないタブで開いている。release(): 開いている
        bool can_close = true;
        int closed = 0;
        std::vector<editor::asset_moves> moved_files;

        bool pinned( const std::filesystem::path& ) const override { return open_in_tab; }
        bool release( const std::filesystem::path& ) override
        {
            if( !open_in_tab )
            {
                return true;   // 開いていない
            }
            if( can_close )
            {
                open_in_tab = false;
                ++closed;
            }
            return can_close;
        }
        void moved( const editor::asset_moves& moves ) override { moved_files.push_back( moves ); }
    };

    struct fixture
    {
        temp_folder project;
        std::filesystem::path root = project.path() / "assets";
        std::filesystem::path trash = project.path() / "out" / "editor_trash";
        editor::text_catalog texts;
        editor::asset_catalog catalog;
        fake_workspace workspace;
        bool& open_in_tab = workspace.open_in_tab;
        bool& can_close = workspace.can_close;
        int& closed = workspace.closed;
        std::vector<editor::asset_focus> restored;   // パネルの代わり
        std::vector<editor::asset_moves>& moved = workspace.moved_files;
        std::unique_ptr<editor::asset_operations> ops;

        fixture()
        {
            editor::add_editor_texts( texts );
            std::filesystem::create_directories( root );
            ops = std::make_unique<editor::asset_operations>(
                editor::asset_operations_context{ .catalog = catalog,
                                                  .texts = texts,
                                                  .source_root = root,
                                                  .trash_root = trash,
                                                  .workspace = &workspace,
                                                  .restored = [ this ]( const editor::asset_focus& f ) { restored.push_back( f ); } } );
        }

        bool exists( std::string_view source ) const { return std::filesystem::exists( root / source ); }
        editor::edit_history& history() { return ops->history(); }
    };
}

TEST_CASE( "asset_history: 新しい操作でやり直しの分を捨て、上限を超えた古いものを捨てる。戻せなければ位置は動かない" )
{
    std::vector<std::string> applied;
    std::vector<std::string> discarded;
    bool allow = true;
    editor::asset_history history(
        [ & ]( editor::asset_record& r, bool undo ) {
            applied.push_back( ( undo ? "undo " : "redo " ) + r.name );
            return allow;
        },
        [ & ]( const editor::asset_record& r ) { discarded.push_back( r.name ); }, 2 );
    CHECK_FALSE( history.can_undo() );
    history.record( { .name = "a" } );
    history.record( { .name = "b" } );
    history.record( { .name = "c" } );
    CHECK( history.size() == 2 );
    CHECK( discarded == std::vector<std::string>{ "a" } );
    CHECK( history.undo_name() == "c" );

    history.undo();
    CHECK( history.undo_name() == "b" );
    CHECK( history.redo_name() == "c" );
    allow = false;
    history.undo();   // 戻せない
    CHECK( history.undo_name() == "b" );
    allow = true;
    history.record( { .name = "d" } );   // c は捨てる
    CHECK( discarded == std::vector<std::string>{ "a", "c" } );
    CHECK_FALSE( history.can_redo() );
    CHECK( applied == std::vector<std::string>{ "undo c", "undo b" } );
}

TEST_CASE_FIXTURE( fixture, "asset_operations: 名前の変更・移動を戻すと元の場所へ。<stylesheet src> も元の文字に戻る" )
{
    (void)catalog.add( make_asset( root, "ui/hud.nss", "style", 1 ) );
    (void)catalog.add( make_asset( root, "ui/main.nui", "ui", 2 ) );
    const std::string markup = "<stylesheet src='hud.nss'/>\n<box/>\n";
    write( root / "ui" / "main.nui", markup );

    REQUIRE( ops->rename( "ui/hud.nss", "theme" ) == std::optional<std::string>( "ui/theme.nss" ) );
    CHECK( read_text( root / "ui" / "main.nui" ) == "<stylesheet src='theme.nss'/>\n<box/>\n" );
    CHECK( history().undo_name() == texts.format( "assets.undo_rename", "ui/hud.nss", "ui/theme.nss" ) );
    REQUIRE( ops->move( "ui/main.nui", "menus" ) );
    CHECK( read_text( root / "menus" / "main.nui" ) == "<stylesheet src='../ui/theme.nss'/>\n<box/>\n" );

    history().undo();   // 移動
    CHECK( exists( "ui/main.nui" ) );
    CHECK_FALSE( exists( "menus/main.nui" ) );
    CHECK( catalog.find( "ui/main.nui" ) != nullptr );
    REQUIRE( restored.size() == 1 );
    CHECK( restored.back().path == "ui/main.nui" );
    CHECK( restored.back().select );
    history().undo();   // 名前の変更
    CHECK( exists( "ui/hud.nss" ) );
    CHECK( exists( "ui/hud.nss.nmeta" ) );
    CHECK( read_text( root / "ui" / "main.nui" ) == markup );
    CHECK( catalog.find( "ui/hud.nss" )->id == ( guid{ 5, 1 } ) );
    CHECK_FALSE( history().can_undo() );

    history().redo();
    history().redo();
    CHECK( exists( "menus/main.nui" ) );
    CHECK( read_text( root / "menus" / "main.nui" ) == "<stylesheet src='../ui/theme.nss'/>\n<box/>\n" );

    // 戻す先が埋まっている・タブで開いている: 戻せず、履歴はそのまま
    write( root / "ui" / "main.nui", "<box/>" );
    history().undo();
    CHECK( exists( "menus/main.nui" ) );
    CHECK( history().can_undo() );
    std::filesystem::remove( root / "ui" / "main.nui" );
    open_in_tab = true;
    history().undo();
    CHECK( exists( "menus/main.nui" ) );
    open_in_tab = false;
    history().undo();
    CHECK( exists( "ui/main.nui" ) );
}

TEST_CASE_FIXTURE( fixture, "asset_operations: 削除は退避し、戻すと GUID ごと戻る。閉じると退避した分は消える" )
{
    (void)catalog.add( make_asset( root, "models/box.glb", "mesh", 3 ) );
    REQUIRE( ops->remove( "models/box.glb" ) );
    CHECK_FALSE( exists( "models/box.glb" ) );
    CHECK( catalog.find( "models/box.glb" ) == nullptr );
    CHECK_FALSE( std::filesystem::is_empty( trash ) );
    CHECK( history().undo_name() == texts.format( "assets.undo_remove", "models/box.glb" ) );

    history().undo();
    CHECK( exists( "models/box.glb" ) );
    CHECK( read_text( root / "models" / "box.glb.nmeta" ).find( ( guid{ 5, 3 } ).to_string() ) != std::string::npos );
    REQUIRE( catalog.find( "models/box.glb" ) != nullptr );
    CHECK( catalog.find( "models/box.glb" )->type == "mesh" );
    history().redo();
    CHECK_FALSE( exists( "models/box.glb" ) );

    const std::filesystem::path own = ops->trash_folder();
    CHECK( own.parent_path() == trash );
    CHECK( std::filesystem::exists( own / ".lock" ) );
    ops.reset();   // エディタを閉じた
    CHECK_FALSE( std::filesystem::exists( own ) );
    CHECK_FALSE( std::filesystem::exists( trash ) );   // 空になれば消す
}

TEST_CASE_FIXTURE( fixture, "asset_operations: 新規作成・フォルダの作成を戻すと退避し、やり直すと戻す" )
{
    const editor::new_asset_kind& kind = editor::new_asset_kinds()[ 0 ];   // .nui と .nss
    REQUIRE( ops->create( "screens", kind ) );
    CHECK( exists( "screens/new_ui.nui" ) );
    history().undo();
    CHECK_FALSE( exists( "screens/new_ui.nui" ) );
    CHECK_FALSE( exists( "screens/new_ui.nss" ) );
    CHECK( catalog.find( "screens/new_ui.nui" ) == nullptr );
    REQUIRE( !restored.empty() );
    CHECK( restored.back().path == "screens" );   // 無くなった: その置き場を見せるだけ
    CHECK_FALSE( restored.back().select );
    history().redo();
    CHECK( exists( "screens/new_ui.nss.nmeta" ) );
    CHECK( catalog.find( "screens/new_ui.nss" ) != nullptr );

    const std::optional<std::string> folder = ops->create_folder( "" );
    REQUIRE( folder );
    history().undo();
    CHECK_FALSE( std::filesystem::exists( root / *folder ) );
    CHECK_FALSE( catalog.has_folder( *folder ) );
    history().redo();
    CHECK( std::filesystem::is_directory( root / *folder ) );
    CHECK( catalog.has_folder( *folder ) );
}

TEST_CASE_FIXTURE( fixture, "asset_operations: write_file は無ければ作り(メタファイルも。戻すと退避)、あれば GUID を保って中身を置き換える(戻すと前の中身)" )
{
    std::vector<std::string> cooked;
    editor::asset_operations writer( { .catalog = catalog,
                                       .texts = texts,
                                       .source_root = root,
                                       .trash_root = project.path() / "out" / "writer_trash",
                                       .cook = [ & ]( std::string_view source ) { cooked.emplace_back( source ); } } );
    std::filesystem::create_directories( root / "models" );
    REQUIRE( writer.write_file( "models/box.nscene", "first" ) );
    CHECK( read_text( root / "models/box.nscene" ) == "first" );
    const asset::asset_entry* made = catalog.find( "models/box.nscene" );
    REQUIRE( made != nullptr );
    const guid id = made->id;
    CHECK( std::filesystem::exists( root / "models/box.nscene.nmeta" ) );
    CHECK( cooked == std::vector<std::string>{ "models/box.nscene" } );

    REQUIRE( writer.write_file( "models/box.nscene", "second", "書き換え" ) );   // 上書き: GUID はそのまま、元に戻すと前の中身
    CHECK( read_text( root / "models/box.nscene" ) == "second" );
    CHECK( catalog.find( "models/box.nscene" )->id == id );
    CHECK( catalog.find_id( id ) == catalog.find( "models/box.nscene" ) );   // GUID でも引ける
    CHECK( catalog.find_id( guid{ 9, 9 } ) == nullptr );
    CHECK( cooked.size() == 2 );
    CHECK( writer.history().undo_name() == "書き換え" );
    REQUIRE( writer.write_file( "models/box.nscene", "second" ) );   // 同じ中身: 記録しない
    CHECK( writer.history().undo_name() == "書き換え" );
    writer.history().undo();   // 前の中身に戻し、変換し直す
    CHECK( read_text( root / "models/box.nscene" ) == "first" );
    CHECK( cooked.back() == "models/box.nscene" );
    writer.history().redo();
    CHECK( read_text( root / "models/box.nscene" ) == "second" );
    writer.history().undo();
    REQUIRE( writer.history().can_undo() );
    writer.history().undo();   // 作ったことを戻す
    CHECK_FALSE( std::filesystem::exists( root / "models/box.nscene" ) );
    CHECK( catalog.find( "models/box.nscene" ) == nullptr );
    CHECK_FALSE( writer.history().can_undo() );

    CHECK_FALSE( writer.write_file( "", "x" ) );
}

TEST_CASE_FIXTURE( fixture, "asset_operations: フォルダの名前の変更・削除を戻す(中のアセットと空のフォルダも)" )
{
    (void)catalog.add( make_asset( root, "ui/hud.nss", "style", 1 ) );
    write( root / "menus" / "pause.nui", "<stylesheet src=\"../ui/hud.nss\"/>" );
    catalog.add_folder( "ui/empty" );
    std::filesystem::create_directories( root / "ui" / "empty" );

    REQUIRE( ops->rename_folder( "ui", "theme" ) == std::optional<std::string>( "theme" ) );
    CHECK( read_text( root / "menus" / "pause.nui" ) == "<stylesheet src=\"../theme/hud.nss\"/>" );
    history().undo();
    CHECK( exists( "ui/hud.nss" ) );
    CHECK( catalog.has_folder( "ui/empty" ) );
    CHECK_FALSE( catalog.has_folder( "theme" ) );
    CHECK( read_text( root / "menus" / "pause.nui" ) == "<stylesheet src=\"../ui/hud.nss\"/>" );
    REQUIRE( !restored.empty() );
    CHECK( restored.back().folder );
    CHECK( restored.back().path == "ui" );

    REQUIRE( ops->remove_folder( "ui" ) );
    CHECK_FALSE( std::filesystem::exists( root / "ui" ) );
    CHECK_FALSE( catalog.has_folder( "ui" ) );
    history().undo();
    CHECK( exists( "ui/hud.nss.nmeta" ) );
    CHECK( catalog.find( "ui/hud.nss" ) != nullptr );
    CHECK( catalog.has_folder( "ui/empty" ) );
    history().redo();
    CHECK_FALSE( std::filesystem::exists( root / "ui" ) );
}

TEST_CASE_FIXTURE( fixture, "asset_operations: フォルダを作って中へ動かし、順に戻す・やり直す" )
{
    (void)catalog.add( make_asset( root, "box.glb", "mesh", 4 ) );
    const std::optional<std::string> folder = ops->create_folder( "" );
    REQUIRE( folder );
    REQUIRE( ops->move( "box.glb", *folder ) );
    history().undo();   // 移動
    history().redo();
    const std::string inside = *folder + "/box.glb";
    CHECK( catalog.find( inside ) != nullptr );
    history().undo();
    history().undo();
    CHECK( exists( "box.glb" ) );
    CHECK_FALSE( catalog.has_folder( *folder ) );
    history().redo();
    history().redo();
    CHECK( catalog.find( inside ) != nullptr );
}

TEST_CASE( "asset_operations: 退避の場所が無ければ削除できない(元に戻せない消し方はしない)" )
{
    temp_folder folder;
    editor::text_catalog texts;
    editor::add_editor_texts( texts );
    editor::asset_catalog catalog;
    (void)catalog.add( make_asset( folder.path(), "box.glb", "mesh", 1 ) );
    editor::asset_operations ops( { .catalog = catalog, .texts = texts, .source_root = folder.path() } );
    CHECK_FALSE( ops.removable() );
    CHECK_FALSE( ops.remove( "box.glb" ) );
    CHECK( std::filesystem::exists( folder.path() / "box.glb" ) );
    CHECK_FALSE( ops.history().can_undo() );
}

TEST_CASE( "asset_operations: 退避のフォルダは起動ごと。前の起動の残り(.lock を消せるもの)は作るときに消す" )
{
    temp_folder folder;
    const std::filesystem::path trash = folder.path() / "editor_trash";
    write( trash / "old" / "1" / "box.glb", "x" );   // 前の起動の残り(閉じ損ねた)
    write( trash / "old" / ".lock", "" );
    write( trash / "older" / "1" / "a.png", "x" );   // .lock の無い古い形
    editor::text_catalog texts;
    editor::add_editor_texts( texts );
    editor::asset_catalog catalog;
    editor::asset_operations ops( { .catalog = catalog, .texts = texts, .source_root = folder.path() / "assets", .trash_root = trash } );
    CHECK_FALSE( std::filesystem::exists( trash / "old" ) );
    CHECK_FALSE( std::filesystem::exists( trash / "older" ) );
    REQUIRE_FALSE( ops.trash_folder().empty() );
    CHECK( ops.removable() );
    CHECK( std::filesystem::is_directory( ops.trash_folder() ) );
}

TEST_CASE_FIXTURE( fixture, "asset_operations: タブで開いていても、削除はタブを閉じてから消す。閉じられなければ消さない" )
{
    (void)catalog.add( make_asset( root, "ui/a.nui", "ui", 1 ) );
    (void)catalog.add( make_asset( root, "ui/b.nui", "ui", 2 ) );
    open_in_tab = true;
    can_close = false;   // シーンなど
    CHECK_FALSE( ops->remove( "ui/a.nui" ) );
    CHECK( exists( "ui/a.nui" ) );
    CHECK_FALSE( ops->remove_folder( "ui" ) );
    CHECK( exists( "ui/b.nui" ) );
    CHECK( closed == 0 );

    can_close = true;
    REQUIRE( ops->remove( "ui/a.nui" ) );
    CHECK( closed == 1 );
    CHECK_FALSE( exists( "ui/a.nui" ) );
    open_in_tab = true;
    REQUIRE( ops->remove_folder( "ui" ) );
    CHECK( closed == 2 );
    CHECK_FALSE( std::filesystem::exists( root / "ui" ) );

    // 名前の変更は、付いていけないタブ(プレイしている間のシーンなど)が開いていれば断る
    history().undo();
    open_in_tab = true;
    CHECK_FALSE( ops->rename( "ui/b.nui", "c" ) );
    CHECK( closed == 2 );
}

TEST_CASE_FIXTURE( fixture, "asset_operations: 名前の変更・移動と、その元に戻す・やり直すは moved で知らせる(開いているタブが付いていく)" )
{
    (void)catalog.add( make_asset( root, "ui/hud.nss", "style", 1 ) );
    REQUIRE( ops->rename( "ui/hud.nss", "theme" ) );
    REQUIRE( moved.size() == 1 );
    CHECK( moved.back() == editor::asset_moves{ { "ui/hud.nss", "ui/theme.nss" } } );
    history().undo();
    REQUIRE( moved.size() == 2 );
    CHECK( moved.back() == editor::asset_moves{ { "ui/theme.nss", "ui/hud.nss" } } );
    REQUIRE( ops->rename_folder( "ui", "screens" ) );
    CHECK( moved.back() == editor::asset_moves{ { "ui/hud.nss", "screens/hud.nss" } } );
    REQUIRE( ops->remove( "screens/hud.nss" ) );
    CHECK( moved.size() == 3 );   // 削除は知らせない(タブは release で閉じる)
}

TEST_CASE_FIXTURE( fixture, "asset_operations: まとめて削除・移動は 1 つの操作。選んだフォルダの中のものは飛ばし、途中でできなければ戻す" )
{
    (void)catalog.add( make_asset( root, "a.glb", "mesh", 1 ) );
    (void)catalog.add( make_asset( root, "b.glb", "mesh", 2 ) );
    (void)catalog.add( make_asset( root, "props/c.glb", "mesh", 3 ) );
    (void)catalog.add( make_asset( root, "props/d.glb", "mesh", 4 ) );

    // 削除: props/c.glb は props ごと消える
    REQUIRE( ops->remove_many( { { .path = "a.glb" }, { .path = "props/c.glb" }, { .path = "props", .folder = true } } ) );
    CHECK_FALSE( exists( "a.glb" ) );
    CHECK_FALSE( std::filesystem::exists( root / "props" ) );
    CHECK( history().undo_name() == texts.format( "assets.undo_remove_many", 2 ) );
    history().undo();   // 1 回で全部戻る
    CHECK( exists( "a.glb" ) );
    CHECK( exists( "props/c.glb" ) );
    CHECK( exists( "props/d.glb.nmeta" ) );
    CHECK( catalog.find( "props/d.glb" ) != nullptr );
    history().redo();
    CHECK_FALSE( exists( "a.glb" ) );
    history().undo();

    // 移動
    const auto moved_to = ops->move_many( { { .path = "a.glb" }, { .path = "b.glb" } }, "props" );
    REQUIRE( moved_to );
    REQUIRE( moved_to->size() == 2 );
    CHECK( ( *moved_to )[ 0 ].to == "props/a.glb" );
    CHECK( ( *moved_to )[ 1 ].to == "props/b.glb" );
    CHECK( history().undo_name() == texts.format( "assets.undo_move_many", 2, "props" ) );
    history().undo();
    CHECK( exists( "a.glb" ) );
    CHECK( exists( "b.glb" ) );

    // 途中でできない(行き先に同じ名前): 動かした分を戻し、履歴に残さない
    write( root / "props" / "b.glb", "x" );
    const std::string before = history().undo_name();
    CHECK_FALSE( ops->move_many( { { .path = "a.glb" }, { .path = "b.glb" } }, "props" ) );
    CHECK( exists( "a.glb" ) );
    CHECK_FALSE( exists( "props/a.glb" ) );
    CHECK( history().undo_name() == before );
}

TEST_CASE_FIXTURE( fixture, "asset_operations: フォルダも中身ごと動かせる。自分の中へは動かさない。元に戻すと戻る" )
{
    (void)catalog.add( make_asset( root, "ui/hud.nss", "style", 1 ) );
    (void)catalog.add( make_asset( root, "screens/main.nui", "ui", 2 ) );
    write( root / "screens" / "main.nui", "<stylesheet src='../ui/hud.nss'/><box/>" );
    catalog.add_folder( "ui/empty" );
    std::filesystem::create_directories( root / "ui" / "empty" );

    CHECK_FALSE( ops->move_many( { { .path = "ui", .folder = true } }, "ui/empty" ) );   // 自分の中へ
    CHECK_FALSE( ops->move_many( { { .path = "ui", .folder = true } }, "" ) );           // 同じ所
    const auto moved_to = ops->move_many( { { .path = "ui", .folder = true } }, "screens" );
    REQUIRE( moved_to );
    CHECK( ( *moved_to )[ 0 ].to == "screens/ui" );
    CHECK( ( *moved_to )[ 0 ].folder );
    CHECK( exists( "screens/ui/hud.nss.nmeta" ) );
    CHECK( catalog.has_folder( "screens/ui/empty" ) );
    CHECK_FALSE( catalog.has_folder( "ui" ) );
    CHECK( read_text( root / "screens" / "main.nui" ) == "<stylesheet src='ui/hud.nss'/><box/>" );
    REQUIRE( !moved.empty() );
    CHECK( moved.back() == editor::asset_moves{ { "ui/hud.nss", "screens/ui/hud.nss" } } );   // 開いているタブが付いていく
    history().undo();
    CHECK( exists( "ui/hud.nss" ) );
    CHECK( catalog.has_folder( "ui/empty" ) );
    CHECK( read_text( root / "screens" / "main.nui" ) == "<stylesheet src='../ui/hud.nss'/><box/>" );
}
