// ランタイム設定のタブ(engine/src/editor/runtime_settings_document.h)と、アセットのフィールド(asset_slot.h)

#include "editor/asset_slot.h"
#include "editor/editor_runtime_settings.h"
#include "editor/runtime_settings_document.h"
#include "ne/app/game_input.h"
#include "ne/app/pipeline_file.h"
#include "ne/asset/runtime_settings_file.h"
#include "ne/editor/editor_texts.h"
#include "ne/editor/selection.h"
#include "support/editor_host_fixture.h"
#include "support/read_file.h"
#include "support/temp_folder.h"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::test;

namespace
{
    using item = editor::runtime_settings_document::item;

    using test::read_text;

    // 元のアセットのフォルダ(folder)に .nrp 2 つ。アセットの一覧(asset_services)は entries から引く(テクスチャも 1 つ: 種類で分ける)
    struct runtime_fixture : editor_host_fixture
    {
        runtime_fixture() : editor_host_fixture( { .viewport = glm::vec2( 800.0f, 500.0f ), .clipboard = false } )
        {
            std::filesystem::create_directories( folder / "pipelines" );
            REQUIRE( app::write_pipeline_file( folder / "pipelines" / "game.nrp", "opaque opaque ne.gbuffer\n" ) );
            REQUIRE( app::write_pipeline_file( folder / "pipelines" / "other.nrp", "opaque opaque ne.gbuffer\n" ) );
            entries = { { .id = game, .type = "render_pipeline", .source = "pipelines/game.nrp" },
                        { .id = other, .type = "render_pipeline", .source = "pipelines/other.nrp" },
                        { .id = guid{ 5, 9 }, .type = "texture", .source = "images/a.png" },
                        { .id = keys, .type = "input", .source = "input/game.ninput" } };
            services.write = [ this ]( std::string_view source, std::string_view contents, std::string_view ) {
                std::ofstream( folder / std::string( source ), std::ios::binary ) << contents;
                return true;
            };
            services.find = [ this ]( const guid& id ) -> const asset::asset_entry* {
                const auto it = std::ranges::find( entries, id, &asset::asset_entry::id );
                return it != entries.end() ? &*it : nullptr;
            };
            services.list = [ this ]( std::string_view type_name ) {
                std::vector<const asset::asset_entry*> out;
                for( const asset::asset_entry& e : entries )
                {
                    if( e.type == type_name )
                    {
                        out.push_back( &e );
                    }
                }
                return out;
            };
            runtime.emplace( folder.path(), services, texts );
            runtime->connected();
        }
        ~runtime_fixture() override { document.reset(); }
        editor::editor_document* current_tab() override { return document.get(); }

        editor::runtime_settings_document& open()
        {
            document = std::make_unique<editor::runtime_settings_document>( editor::runtime_settings_document_desc{
                .host = host, .panel = "doc.1", .file = folder / "runtime.nrs", .runtime = *runtime, .assets = &services, .saved = [ this ]( const std::filesystem::path& f ) {
                    cooked.push_back( f );
                    return true;
                } } );
            frame();
            frame();
            return *document;
        }

        const guid game{ 5, 1 };
        const guid other{ 5, 2 };
        const guid keys{ 5, 3 };
        temp_folder folder{ "runtime_settings_document" };
        std::vector<asset::asset_entry> entries;
        editor::asset_services services;
        std::optional<editor::editor_runtime_settings> runtime;
        std::vector<std::filesystem::path> cooked;
        std::unique_ptr<editor::runtime_settings_document> document;
    };
}

TEST_CASE_FIXTURE( runtime_fixture, "runtime_settings_document: ファイルが無ければ空(標準のパイプライン)で開き、一覧から選んで保存で作る。保存すると読み直して変換を頼む" )
{
    editor::runtime_settings_document& d = open();
    CHECK( d.title() == "runtime.nrs" );
    CHECK_FALSE( d.modified() );
    CHECK( d.can_save() );   // 無いので保存で作れる
    editor::asset_slot& slot = d.slot( item::pipeline );
    CHECK( doc.text( slot.name() ) == texts( "runtime.standard" ) );
    CHECK( ( doc.state( d.open_button( item::pipeline ) ) & ui::state_bit::disabled ) != 0 );   // 開くものが無い

    // 押すと一覧: 先頭は「標準」、その種類だけ(テクスチャは出ない)
    click( slot.box() );
    REQUIRE( slot.menu().is_open() );
    CHECK( slot.menu().row( 0, 3 ) );
    CHECK_FALSE( slot.menu().row( 0, 4 ) );   // 標準・区切り・game・other
    frame( click_at( center( slot.menu().doc(), slot.menu().row( 0, 3 ) ) ) );   // other
    CHECK( d.settings().pipeline == other );
    CHECK( d.modified() );
    CHECK( runtime->unsaved() );   // 「ゲームで使う」は押せない
    CHECK( doc.text( slot.name() ) == "other.nrp" );
    CHECK( ( doc.state( d.open_button( item::pipeline ) ) & ui::state_bit::disabled ) == 0 );
    CHECK( d.history().undo_name() == texts( "runtime.undo_pipeline" ) );

    REQUIRE( d.save() );
    CHECK_FALSE( d.modified() );
    frame();
    CHECK_FALSE( runtime->unsaved() );
    CHECK( asset::parse_runtime_settings( read_text( folder / "runtime.nrs" ) )->pipeline == other );
    CHECK( runtime->settings().pipeline == other );   // ほかのワークスペースのパネルのパイプラインが替わる
    REQUIRE( cooked.size() == 1 );
    CHECK( cooked[ 0 ] == folder / "runtime.nrs" );

    // 開く: パイプラインのワークスペースで開く求め
    click( d.open_button( item::pipeline ) );
    const std::optional<editor::document_link> link = d.take_link();
    REQUIRE( link );
    CHECK( link->asset_type == app::pipeline_asset_type );
    CHECK( link->file == folder / "pipelines" / "other.nrp" );
}

TEST_CASE_FIXTURE( runtime_fixture, "runtime_settings_document: ×・落とす・元に戻す。見つからない GUID と書き間違いは理由を出す。外の書き換えは直していない間だけ読み直す" )
{
    std::ofstream( folder / "runtime.nrs", std::ios::binary ) << asset::serialize_runtime_settings( { .pipeline = game } );
    runtime->reload();
    editor::runtime_settings_document& d = open();
    editor::asset_slot& slot = d.slot( item::pipeline );
    CHECK( doc.text( slot.name() ) == "game.nrp" );

    // × で標準に、元に戻すと戻る
    click( slot.clear_box() );
    CHECK_FALSE( d.settings().pipeline.valid() );
    d.history().undo();
    CHECK( d.settings().pipeline == game );

    // アセットのパネルから .nrp を落とす(違う種類は入れない)
    dragging = &entries[ 2 ];
    frame( release_at( center( doc, slot.box() ) ) );
    CHECK( d.settings().pipeline == game );
    dragging = &entries[ 1 ];
    frame( release_at( center( doc, slot.box() ) ) );
    dragging = nullptr;
    CHECK( d.settings().pipeline == other );

    // 外で書き換えても、直している間は読み直さない
    std::ofstream( folder / "runtime.nrs", std::ios::binary ) << asset::serialize_runtime_settings( { .pipeline = guid{ 5, 77 } } );
    std::filesystem::last_write_time( folder / "runtime.nrs", std::filesystem::file_time_type::clock::now() + std::chrono::seconds( 5 ) );
    frame( at( glm::vec2( -10.0f ) ), 0.6f );
    CHECK( d.settings().pipeline == other );
    d.revert();
    CHECK( d.settings().pipeline == guid{ 5, 77 } );   // 見つからない
    CHECK( slot.missing() );
    CHECK( doc.text( slot.name() ) == std::format( "{}({})", guid{ 5, 77 }.to_string(), texts( "runtime.missing" ) ) );

    // 直していなければ読み直す(「ゲームで使う」が書いた)
    std::ofstream( folder / "runtime.nrs", std::ios::binary ) << asset::serialize_runtime_settings( { .pipeline = game } );
    std::filesystem::last_write_time( folder / "runtime.nrs", std::filesystem::file_time_type::clock::now() + std::chrono::seconds( 10 ) );
    frame( at( glm::vec2( -10.0f ) ), 0.6f );
    CHECK( d.settings().pipeline == game );
    CHECK_FALSE( d.history().can_undo() );

    // 書き間違い: 理由を出し、直すと書き直して直る
    std::ofstream( folder / "runtime.nrs", std::ios::binary ) << "pipeline = nope\n";
    d.revert();
    CHECK_FALSE( d.valid() );
    CHECK_FALSE( doc.text( d.problem_text() ).empty() );
    d.set( item::pipeline, other );
    CHECK( d.valid() );
    CHECK( asset::parse_runtime_settings( d.text() )->pipeline == other );
}

TEST_CASE_FIXTURE( runtime_fixture, "runtime_settings_document: 入力の割り当て(空なら無し)。選ぶと書き、ほかの項目は残す。開くは入力のワークスペース" )
{
    std::ofstream( folder / "runtime.nrs", std::ios::binary ) << asset::serialize_runtime_settings( { .pipeline = game } );
    runtime->reload();
    editor::runtime_settings_document& d = open();
    editor::asset_slot& slot = d.slot( item::input );
    CHECK( doc.text( slot.name() ) == texts( "runtime.none" ) );
    CHECK( ( doc.state( d.open_button( item::input ) ) & ui::state_bit::disabled ) != 0 );

    // 一覧はその種類だけ: なし・区切り・game.ninput
    click( slot.box() );
    REQUIRE( slot.menu().is_open() );
    CHECK( slot.menu().row( 0, 2 ) );
    CHECK_FALSE( slot.menu().row( 0, 3 ) );
    frame( click_at( center( slot.menu().doc(), slot.menu().row( 0, 2 ) ) ) );
    CHECK( d.settings().input == keys );
    CHECK( d.settings().pipeline == game );
    CHECK( doc.text( slot.name() ) == "game.ninput" );
    CHECK( d.history().undo_name() == texts( "runtime.undo_input" ) );

    REQUIRE( d.save() );
    const auto saved = asset::parse_runtime_settings( read_text( folder / "runtime.nrs" ) );
    REQUIRE( saved );
    CHECK( saved->input == keys );
    CHECK( saved->pipeline == game );

    click( d.open_button( item::input ) );
    const std::optional<editor::document_link> link = d.take_link();
    REQUIRE( link );
    CHECK( link->asset_type == app::input_asset_type );
    CHECK( link->file == folder / "input" / "game.ninput" );

    // × で無しに
    click( slot.clear_box() );
    CHECK_FALSE( d.settings().input.valid() );
    CHECK( d.settings().pipeline == game );
}

TEST_CASE_FIXTURE( runtime_fixture, "asset_slot: 一覧が無ければ「空」だけ。同じものを選んでも知らせない" )
{
    editor::runtime_settings_document& d = open();
    (void)d;
    editor::asset_slot slot( { .doc = doc, .input = input, .root = root, .parent = view, .type = "render_pipeline", .empty_text = "なし", .missing_text = "無い" } );
    slot.show( game );
    CHECK_FALSE( slot.missing() );   // アセットの一覧が無ければ見つからないとは言えない: GUID のまま
    CHECK( doc.text( slot.name() ) == game.to_string() );
    slot.show( {} );
    CHECK( doc.text( slot.name() ) == "なし" );
    CHECK_FALSE( slot.missing() );
}
