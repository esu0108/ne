// エディタで開いている対象(engine/src/editor/document_manager.h)と、ドッキングで後から足して消すパネル(ne/ui/dock.h)

#include "editor/document_kinds.h"
#include "ne/app/pipeline_file.h"
#include "editor/document_manager.h"
#include "editor/editor_camera.h"
#include "editor/editor_workspace.h"
#include "editor/editor_workspaces.h"
#include "editor/input_document.h"
#include "editor/material_document.h"
#include "editor/mesh_document.h"
#include "editor/pipeline_preview.h"
#include "editor/editor_runtime_settings.h"
#include "ne/asset/runtime_settings_file.h"
#include "editor/sound_document.h"
#include "editor/log_buffer.h"
#include "editor/nss_document.h"
#include "editor/scene_tab.h"
#include "editor/strings_document.h"
#include "editor/ui_layout_document.h"
#include "ne/editor/editor_texts.h"
#include "ne/core/utf8.h"
#include "ne/editor/selection.h"
#include "support/pointer_input.h"
#include "support/temp_folder.h"

#include <doctest/doctest.h>

#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace ne;
using namespace ne::test;

namespace
{
    constexpr glm::vec2 viewport( 1000.0f, 700.0f );

    // テスト用の対象: 文字列を 1 つ持つ
    class fake_document final : public editor::editor_document
    {
    public:
        fake_document( std::vector<std::string> panel_names, std::filesystem::path path )
            : m_panels( std::move( panel_names ) ),
              m_file( std::move( path ) ),
              m_history( [ this ] { return value; }, [ this ]( std::string_view text ) { value = std::string( text ); } )
        {
            m_history.reset();
        }

        void edit( std::string next )
        {
            value = std::move( next );
            m_history.changed( "変更" );
        }

        std::span<const std::string> panels() const noexcept override { return m_panels; }
        std::string title() const override { return path_to_utf8( m_file.filename() ); }
        std::string file_name() const override { return title(); }
        const std::filesystem::path& file() const noexcept override { return m_file; }
        bool modified() const override { return m_history.modified(); }
        bool can_save() const override { return savable; }
        ne::result<void> save() override
        {
            ++saves;
            if( fail_save )
            {
                return ne::make_error( "書けません" );
            }
            m_history.commit();
            m_history.mark_saved();
            return {};
        }
        bool can_revert() const override { return true; }
        void revert() override {}
        editor::edit_history& history() override { return m_history; }
        void set_active( bool shown ) override
        {
            active = shown;
        }
        void process( const editor::editor_frame& ) override { ++processed; }
        bool can_move_file() const override { return movable; }
        void file_moved( const std::filesystem::path& to ) override { m_file = to; }
        void references_moved( const std::filesystem::path&, const editor::asset_moves& moves ) override
        {
            references.push_back( moves );
            file_at_references = m_file;   // 前の名前のまま呼ばれる
        }
        std::optional<editor::document_link> take_link() override { return std::exchange( link, std::nullopt ); }
        void reveal( const std::filesystem::path& requested, std::string_view anchor ) override { revealed.emplace_back( requested, anchor ); }
        std::optional<editor::dialog_desc> take_question() override { return std::exchange( question, std::nullopt ); }
        void answered( u32 button ) override { answers.push_back( button ); }


        std::string value = "a";
        bool movable = true;
        std::vector<editor::asset_moves> references;
        std::filesystem::path file_at_references;
        bool active = false;
        bool fail_save = false;
        bool savable = true;
        int saves = 0;
        int processed = 0;
        std::optional<editor::document_link> link;
        std::vector<std::pair<std::filesystem::path, std::string>> revealed;
        std::optional<editor::dialog_desc> question;
        std::vector<u32> answers;

    private:
        std::vector<std::string> m_panels;
        std::filesystem::path m_file;
        editor::snapshot_history m_history;
    };

    struct manager_fixture
    {
        // ドッキングのパネルを document_manager より先に作る
        bool add_panels()
        {
            for( const char* id : { "scene", "hierarchy", "inspector" } )
            {
                dock.add_panel( id, id );
            }
            return true;
        }

        manager_fixture()
        {
            editor::add_editor_texts( texts );
            ui::dock_layout l;
            l.dock( "scene", ui::dock_layout::none, ui::dock_side::center );
            l.dock( "hierarchy", ui::dock_layout::none, ui::dock_side::left, 0.2f );
            l.dock( "inspector", ui::dock_layout::none, ui::dock_side::right, 0.25f );
            dock.set_layout( std::move( l ) );
            layer = root.add_layer( doc, input, { .order = 0, .default_focus = true } );
            scene = std::make_unique<fake_document>( std::vector<std::string>{ "scene" }, "main.nscene" );
            documents.attach( *scene, "scene" );
            documents.add_kind( "text", [ this ]( const editor::document_open& o ) -> ne::result<std::unique_ptr<editor::editor_document>> {
                if( o.file.filename() == "broken.txt" )
                {
                    return ne::make_error( "読めません" );
                }
                auto made = std::make_unique<fake_document>( std::vector<std::string>{ o.panel }, o.file );
                opened.push_back( made.get() );
                return std::unique_ptr<editor::editor_document>( std::move( made ) );
            } );
            frame();
        }
        ~manager_fixture() { root.remove_layer( layer ); }

        void frame( const platform::input_state& raw = at( glm::vec2( -10.0f ) ) )
        {
            root.begin_frame( raw, {}, 0.016f );
            input.process( root.input( layer ), {}, 0.016f );
            dialog.process();
            if( const auto chosen = dialog.chosen() )
            {
                window_may_close = documents.answer( *chosen );
            }
            dock.process();
            documents.process( { .raw = raw, .input = root.input( layer ), .delta_time = 0.016f, .selected = selected } );
            documents.update( 0.016f, false );
            doc.update( viewport, 1.0f, 0.016f );
            dialog.end_frame( viewport, 1.0f );
            root.end_frame( viewport, 1.0f );
        }

        fake_document& open( std::string_view file )
        {
            auto out = documents.open( "text", file );
            REQUIRE( out );
            frame();
            return static_cast<fake_document&>( *out.value() );
        }

        glm::vec2 center_of( const ui::rect& r ) const { return ( r.min + r.max ) * 0.5f; }
        glm::vec2 close_button( std::string_view panel ) const
        {
            const ui::node tab = dock.tab( panel );
            return center_of( doc.bounds( doc.next_sibling( doc.first_child( tab ) ) ) );   // 題の次が ×
        }

        ui::text_system text;
        ui::ui_root root{ text };
        ui::document doc{ text };
        ui::interaction input{ doc };
        ui::ui_layer layer = ui::no_layer;
        ui::dock_space dock{ doc, input, doc.root() };
        bool panels_ready = add_panels();
        editor::text_catalog texts;
        editor::confirm_dialog dialog{ text, root };
        editor::selection selected;
        editor::document_manager documents{ { .dock = dock,
                                              .doc = doc,
                                              .input = input,
                                              .root = root,
                                              .texts = texts,
                                              .dialog = dialog,
                                              .home_panel = "scene",
                                              .workspace = "scene" } };
        std::unique_ptr<fake_document> scene;
        std::vector<fake_document*> opened;
        bool window_may_close = false;
    };
}

TEST_CASE_FIXTURE( manager_fixture, "document_manager: 開くと真ん中にタブを足して選ぶ。同じファイルはそのタブを選ぶ。開けなければエラー" )
{
    CHECK( documents.is_active( *scene ) );
    CHECK( scene->processed > 0 );

    fake_document& a = open( "a.txt" );
    CHECK( documents.size() == 2 );
    CHECK( documents.is_active( a ) );
    CHECK( a.active );
    CHECK_FALSE( scene->active );
    CHECK( a.panels().front().starts_with( editor::document_manager::panel_prefix ) );
    CHECK( dock.layout().group_of( a.panels().front() ) == dock.layout().group_of( "scene" ) );   // シーンの隣のタブ
    CHECK( dock.visible( a.panels().front() ) );
    const int scene_processed = scene->processed;
    const int a_processed = a.processed;
    frame();
    CHECK( scene->processed == scene_processed + 1 );   // 選んでいない対象も動かす(並べて見えていれば触れる)
    CHECK( a.processed == a_processed + 1 );

    fake_document& b = open( "b.txt" );
    CHECK( documents.is_active( b ) );
    auto again = documents.open( "text", "a.txt" );
    REQUIRE( again );
    CHECK( again.value() == &a );
    CHECK( documents.size() == 3 );
    CHECK( documents.is_active( a ) );
    frame();
    CHECK( dock.visible( a.panels().front() ) );

    CHECK_FALSE( documents.open( "text", "broken.txt" ) );
    CHECK_FALSE( documents.open( "image", "c.png" ) );
    CHECK( documents.size() == 3 );
    CHECK( dock.layout().panels().size() == 5 );   // 開けなかったタブは残さない
    CHECK( documents.can_open( "text" ) );
    CHECK_FALSE( documents.can_open( "image" ) );
}

TEST_CASE_FIXTURE( manager_fixture, "document_manager: file_of で幾つものファイルを 1 つのタブに。開く・選ぶと reveal。take_link() の求めは集めて take_links() で渡す" )
{
    documents.add_kind(
        "strings",
        [ this ]( const editor::document_open& o ) -> ne::result<std::unique_ptr<editor::editor_document>> {
            auto made = std::make_unique<fake_document>( std::vector<std::string>{ o.panel }, o.file );
            opened.push_back( made.get() );
            return std::unique_ptr<editor::editor_document>( std::move( made ) );
        },
        {}, []( const std::filesystem::path& f ) { return f.parent_path(); } );
    const std::filesystem::path folder = "strings";
    auto first = documents.open( "strings", folder / "en.ntxt", "hud.start" );
    REQUIRE( first );
    REQUIRE( opened.size() == 1 );
    CHECK( opened[ 0 ]->file() == folder );
    using revealed_list = std::vector<std::pair<std::filesystem::path, std::string>>;
    CHECK( opened[ 0 ]->revealed == revealed_list{ { folder / "en.ntxt", "hud.start" } } );
    auto second = documents.open( "strings", folder / "ja.ntxt" );
    REQUIRE( second );
    CHECK( second.value() == first.value() );
    CHECK( opened.size() == 1 );
    CHECK( opened[ 0 ]->revealed.back() == std::pair<std::filesystem::path, std::string>{ folder / "ja.ntxt", "" } );

    // 対象が求めたもの: 集めるだけ(開くのは呼ぶ側。エディタはワークスペースを切り替えてから)
    scene->link = editor::document_link{ .asset_type = "text", .file = "linked.txt", .anchor = "here" };
    frame();
    CHECK_FALSE( scene->link );
    CHECK( opened.size() == 1 );
    const std::vector<editor::document_link> links = documents.take_links();
    REQUIRE( links.size() == 1 );
    CHECK( links[ 0 ].file == "linked.txt" );
    CHECK( documents.take_links().empty() );
    REQUIRE( documents.open( links[ 0 ].asset_type, links[ 0 ].file, links[ 0 ].anchor ) );
    REQUIRE( opened.size() == 2 );
    CHECK( opened[ 1 ]->file() == "linked.txt" );
    CHECK( opened[ 1 ]->revealed == revealed_list{ { "linked.txt", "here" } } );
    CHECK( documents.is_active( *opened[ 1 ] ) );
}

TEST_CASE_FIXTURE( manager_fixture, "document_manager: 種類ごとの格納先。同じ種類が見えていればその隣、無ければ決めたパネルの横" )
{
    documents.add_kind(
        "side",
        [ this ]( const editor::document_open& o ) -> ne::result<std::unique_ptr<editor::editor_document>> {
            return std::unique_ptr<editor::editor_document>( std::make_unique<fake_document>( std::vector<std::string>{ o.panel }, o.file ) );
        },
        { .neighbor = "scene", .side = ui::dock_side::left, .share = 0.3f } );
    CHECK_FALSE( documents.has_open( "side" ) );
    auto a = documents.open( "side", "a.side" );
    REQUIRE( a );
    frame();
    CHECK( documents.has_open( "side" ) );
    const std::string first = a.value()->panels().front();
    CHECK( dock.layout().group_of( first ) != dock.layout().group_of( "scene" ) );
    CHECK( dock.content_bounds( first ).max.x <= dock.content_bounds( "scene" ).min.x + 0.5f );   // シーンの左
    auto b = documents.open( "side", "b.side" );
    REQUIRE( b );
    frame();
    CHECK( dock.layout().group_of( b.value()->panels().front() ) == dock.layout().group_of( first ) );   // 同じ種類の隣のタブ
    CHECK_FALSE( documents.has_open( "image" ) );
}

TEST_CASE_FIXTURE( manager_fixture, "document_manager: タブを選び替えると選んでいる対象も替わる。中を押した対象も選ぶ" )
{
    fake_document& a = open( "a.txt" );
    frame( click_at( glm::vec2( doc.bounds( dock.tab( "scene" ) ).min.x + 4.0f, center_of( doc.bounds( dock.tab( "scene" ) ) ).y ) ) );
    frame();
    CHECK( dock.visible( "scene" ) );
    CHECK( documents.is_active( *scene ) );
    CHECK_FALSE( a.active );

    // a をシーンの右に分けて並べ、両方見えるようにする
    ui::dock_layout l = dock.layout();
    REQUIRE( l.dock( a.panels().front(), l.group_of( "scene" ), ui::dock_side::right ) );
    dock.set_layout( std::move( l ) );
    frame();
    frame( click_at( center_of( dock.content_bounds( a.panels().front() ) ) ) );
    CHECK( documents.is_active( a ) );
    frame( click_at( center_of( dock.content_bounds( "scene" ) ) ) );
    CHECK( documents.is_active( *scene ) );
    frame( click_at( center_of( dock.content_bounds( "hierarchy" ) ) ) );
    CHECK( documents.is_active( *scene ) );   // ほかのパネルを押しても替えない
}

TEST_CASE_FIXTURE( manager_fixture, "document_manager: 選ぶのは今のワークスペースの対象だけ。切り替えるとそこで最後に選んだ対象に戻り、無ければ選んでいる対象は無し" )
{
    fake_document& a = open( "a.txt" );   // 決めていない種類は開いたときのワークスペース(scene)
    documents.add_kind( "material", [ this ]( const editor::document_open& o ) -> ne::result<std::unique_ptr<editor::editor_document>> {
        auto made = std::make_unique<fake_document>( std::vector<std::string>{ o.panel }, o.file );
        opened.push_back( made.get() );
        return std::unique_ptr<editor::editor_document>( std::move( made ) );
    }, { .workspace = "material" } );
    documents.set_workspace( "material" );   // editor_documents が切り替えてから開く(ドッキングの配置は替えない)
    REQUIRE( documents.open( "material", "m.nmat" ) );
    frame();
    fake_document& m = *opened.back();
    CHECK( documents.active() == &m );

    // ほかのワークスペースの対象は、見えていても押しても選ばない
    frame( click_at( center_of( dock.content_bounds( a.panels().front() ) ) ) );
    CHECK( documents.active() == &m );

    // 対象の無いワークスペース: 保存・元に戻すの対象は無し
    documents.set_workspace( "audio" );
    CHECK( documents.active() == nullptr );   // すぐ替わる(同じフレームの保存も対象が無い)
    frame();
    CHECK( documents.active() == nullptr );
    CHECK_FALSE( m.active );
    CHECK_FALSE( documents.history().can_undo() );
    CHECK( documents.status().empty() );

    documents.set_workspace( "scene" );
    CHECK( documents.active() == &a );
    frame();
    CHECK( documents.active() == &a );   // シーンではなく、最後に選んだもの
    documents.set_workspace( "material" );
    frame();
    CHECK( documents.active() == &m );

    // 未保存の対象のあるワークスペース
    CHECK_FALSE( documents.modified_in( "material" ) );
    m.edit( "b" );
    frame();
    CHECK( documents.modified_in( "material" ) );
    CHECK_FALSE( documents.modified_in( "scene" ) );
    CHECK_FALSE( documents.modified_in( "audio" ) );

    // 閉じると同じワークスペースの見えているものを選ぶ(無ければ無し)
    CHECK( documents.discard( m ) );
    frame();
    CHECK( documents.active() == nullptr );
}

TEST_CASE_FIXTURE( manager_fixture, "document_manager: 選んでいる対象の無いワークスペースで開いた対象は、すぐ選ぶ(set_active が呼ばれる)" )
{
    (void)open( "a.txt" );
    documents.add_kind( "material", [ this ]( const editor::document_open& o ) -> ne::result<std::unique_ptr<editor::editor_document>> {
        auto made = std::make_unique<fake_document>( std::vector<std::string>{ o.panel }, o.file );
        opened.push_back( made.get() );
        return std::unique_ptr<editor::editor_document>( std::move( made ) );
    }, { .workspace = "material" } );
    documents.set_workspace( "material" );   // まだ何も開いていない: 選んでいる対象は無し
    CHECK( documents.active() == nullptr );
    REQUIRE( documents.open( "material", "m.nmat" ) );   // 足した対象の番号が、前の「無し」の番号と同じでも選ぶ
    fake_document& m = *opened.back();
    CHECK( documents.active() == &m );
    CHECK( m.active );
    frame();
    CHECK( m.active );
}

TEST_CASE_FIXTURE( manager_fixture, "document_manager: ワークスペースに戻ると、並べて見えていても最後に選んだ対象(見えていたものを新しく見えたことにしない)" )
{
    fake_document& a = open( "a.txt" );
    fake_document& b = open( "b.txt" );
    ui::dock_layout l = dock.layout();
    (void)l.dock( b.panels().front(), ui::dock_layout::none, ui::dock_side::right, 0.3f );   // a と b を並べる
    dock.set_layout( std::move( l ) );
    frame();
    REQUIRE( dock.visible( a.panels().front() ) );
    REQUIRE( dock.visible( b.panels().front() ) );
    frame( click_at( center_of( dock.content_bounds( b.panels().front() ) ) ) );
    CHECK( documents.active() == &b );

    documents.set_workspace( "audio" );
    frame();
    documents.set_workspace( "scene" );
    frame();
    CHECK( documents.active() == &b );
}

TEST_CASE_FIXTURE( manager_fixture, "add_document_kinds: 種類ごとに開くワークスペース(マテリアル・入力の割り当て・ランタイム設定は自分のワークスペース)" )
{
    editor::pipeline_preview preview{ { .base = std::string() } };
    const editor::asset_services services;
    editor::editor_runtime_settings runtime( {}, services, texts );
    editor::add_document_kinds( documents, { .preview = preview, .runtime = &runtime, .services = &services } );
    CHECK( documents.workspace_of( app::pipeline_asset_type ) == editor::workspaces::pipeline );
    CHECK( documents.workspace_of( editor::ui_asset_type ) == editor::workspaces::ui );
    CHECK( documents.workspace_of( editor::style_asset_type ) == editor::workspaces::ui );   // .nui と同じ
    CHECK( documents.workspace_of( editor::strings_asset_type ) == editor::workspaces::localization );
    CHECK( documents.workspace_of( editor::sound_asset_type ) == editor::workspaces::audio );
    CHECK( documents.workspace_of( editor::model_document_kind ) == editor::workspaces::model );
    CHECK( documents.workspace_of( editor::material_asset_type ) == editor::workspaces::material );
    CHECK( documents.workspace_of( editor::input_asset_type ) == editor::workspaces::input );
    CHECK( documents.workspace_of( asset::runtime_settings_asset_type ) == editor::workspaces::runtime );

    // ランタイム設定のワークスペースに入ると runtime.nrs を開く(ファイルが無くても。保存で作る)
    const std::filesystem::path no_ui;
    const temp_folder settings_folder( "document_kinds_runtime" );
    const std::filesystem::path settings_file = settings_folder / "runtime.nrs";
    editor::open_workspace_files( documents, editor::workspaces::runtime, { .ui = no_ui, .runtime = settings_file } );
    CHECK( documents.has_open( asset::runtime_settings_asset_type ) );
    REQUIRE( documents.find( settings_file ) != nullptr );
    CHECK( documents.discard( *documents.find( settings_file ) ) );   // runtime より先に閉じる
}

TEST_CASE_FIXTURE( manager_fixture, "document_manager: 元に戻すは対象ごと。タブの題は未保存なら ●" )
{
    fake_document& a = open( "a.txt" );
    a.edit( "b" );
    frame();
    CHECK( documents.active()->history().undo_name() == "変更" );
    CHECK( documents.any_modified() );
    CHECK( doc.text( doc.first_child( dock.tab( a.panels().front() ) ) ) == "● a.txt" );
    CHECK_FALSE( scene->history().can_undo() );

    scene->edit( "x" );   // 選んでいない対象の変化も記録する
    frame();
    CHECK( scene->history().can_undo() );

    documents.active()->history().undo();
    CHECK( a.value == "a" );
    frame();
    CHECK( doc.text( doc.first_child( dock.tab( a.panels().front() ) ) ) == "a.txt" );
}

TEST_CASE_FIXTURE( manager_fixture, "document_manager: × で閉じる。未保存なら確認、保存・保存しない・キャンセル" )
{
    fake_document& a = open( "a.txt" );
    const std::string panel_a = a.panels().front();
    frame( click_at( close_button( panel_a ) ) );   // 変更なし: すぐ閉じる
    CHECK( documents.size() == 1 );
    CHECK_FALSE( dock.layout().contains( panel_a ) );
    CHECK_FALSE( dock.content( panel_a ).valid() );
    CHECK( documents.is_active( *scene ) );
    CHECK( scene->active );

    fake_document& b = open( "b.txt" );
    const std::string panel_b = b.panels().front();
    b.edit( "changed" );
    frame();
    frame( click_at( close_button( panel_b ) ) );
    CHECK( dialog.is_open() );
    CHECK( documents.asking() );
    frame();
    frame( click_at( center_of( dialog.doc().bounds( dialog.button( 2 ) ) ) ) );   // キャンセル
    frame();
    CHECK( documents.size() == 2 );
    CHECK_FALSE( documents.asking() );

    frame( click_at( close_button( panel_b ) ) );
    frame();
    frame( click_at( center_of( dialog.doc().bounds( dialog.button( 0 ) ) ) ) );   // 保存
    frame();
    CHECK( documents.size() == 1 );   // 保存してから閉じた
    CHECK_FALSE( window_may_close );
}

TEST_CASE_FIXTURE( manager_fixture, "document_manager: discard は確認せずに閉じる(未保存でも)。シーンと、保存するか聞いている途中のものは閉じない" )
{
    fake_document& a = open( "a.txt" );
    const std::string panel_a = a.panels().front();
    a.edit( "changed" );
    frame();
    CHECK( documents.discard( a ) );
    CHECK_FALSE( dialog.is_open() );
    CHECK( documents.size() == 1 );
    CHECK_FALSE( dock.layout().contains( panel_a ) );
    CHECK( documents.is_active( *scene ) );
    CHECK_FALSE( documents.discard( *scene ) );   // シーンは閉じない

    fake_document& b = open( "b.txt" );
    b.edit( "changed" );
    frame();
    frame( click_at( close_button( b.panels().front() ) ) );
    REQUIRE( documents.asking() );
    CHECK_FALSE( documents.discard( b ) );   // 聞いている途中
    CHECK( documents.size() == 2 );
}

TEST_CASE_FIXTURE( manager_fixture, "document_manager: files_moved はすべての対象に references_moved(前の名前のまま)、動いた対象に file_moved" )
{
    fake_document& a = open( "a.txt" );
    fake_document& b = open( "b.txt" );
    const std::filesystem::path here( "." );
    const editor::asset_moves moves{ { "a.txt", "sub/c.txt" } };
    documents.files_moved( here, moves );
    CHECK( a.file() == here / "sub/c.txt" );
    CHECK( a.file_at_references == std::filesystem::path( "a.txt" ) );
    CHECK( b.file() == std::filesystem::path( "b.txt" ) );   // 動いていない
    REQUIRE( b.references.size() == 1 );                      // 指しているものは直せるように、動いていない対象にも
    CHECK( b.references[ 0 ] == moves );
    CHECK( documents.find( here / "sub/c.txt" ) == &a );
}

TEST_CASE_FIXTURE( manager_fixture, "scene_tab: シーンのファイルが動くと付いていく。プレイしている間は付いていけない" )
{
    entt::registry registry;
    scene::component_registry components;
    bool playing = false;
    const editor::document_host host{ .doc = doc, .input = input, .root = root, .texts = texts };
    editor::scene_tab tab( { .host = host,
                             .outline = dock.content( "hierarchy" ),
                             .properties = dock.content( "inspector" ),
                             .registry = registry,
                             .components = components,
                             .selected = selected,
                             .playing = [ & ] { return playing; },
                             .panels = { "scene" },
                             .file = "scenes/main.nscene" } );
    CHECK( tab.can_move_file() );
    playing = true;
    CHECK_FALSE( tab.can_move_file() );
    playing = false;
    tab.file_moved( "levels/first.nscene" );
    CHECK( tab.file() == std::filesystem::path( "levels/first.nscene" ) );
    CHECK( tab.title().find( "first.nscene" ) != std::string::npos );
}

TEST_CASE_FIXTURE( manager_fixture, "editor_workspace: 付いていけないタブ・閉じる・付いていかせる(パイプラインのパスも)・ゲームのコードの中の古い名前は知らせる" )
{
    const std::filesystem::path here( "." );
    const temp_folder folder( "editor_workspace" );
    const std::filesystem::path code = folder / "src";
    std::filesystem::create_directories( code );
    std::ofstream( code / "game.cpp", std::ios::binary ) << "auto scene = \"main.nscene\";\n"
                                                             "auto pipeline = \"pipelines/game.nrp\";\n"
                                                             "auto ui = \"ui/hud.nui\";\n";
    std::filesystem::path pipeline = here / "pipelines/game.nrp";
    std::filesystem::path ui_path = here / "ui/hud.nui";
    editor::editor_workspace workspace( { .documents = documents,
                                          .texts = texts,
                                          .source_root = here,
                                          .game_files = { &pipeline, &ui_path },
                                          .code_folders = { code } } );
    fake_document& a = open( "a.txt" );
    CHECK_FALSE( workspace.pinned( "a.txt" ) );
    a.movable = false;   // プレイしている間のシーンのように
    CHECK( workspace.pinned( "a.txt" ) );
    CHECK_FALSE( workspace.pinned( "none.txt" ) );   // 開いていない

    CHECK( workspace.release( "none.txt" ) );
    CHECK_FALSE( workspace.release( "main.nscene" ) );   // シーンは閉じない
    CHECK( workspace.release( "a.txt" ) );
    CHECK( documents.size() == 1 );

    fake_document& b = open( "b.txt" );
    editor::log_buffer seen( editor::log_buffer::default_limit, true );
    workspace.moved( { { "b.txt", "docs/b.txt" }, { "pipelines/game.nrp", "pipelines/main.nrp" }, { "main.nscene", "levels/first.nscene" } } );
    seen.update();
    CHECK( b.file() == here / "docs/b.txt" );
    CHECK( pipeline == here / "pipelines/main.nrp" );
    std::vector<std::string> warnings;
    for( const editor::log_entry& e : seen.entries() )
    {
        if( e.text.find( "game.cpp(" ) != std::string::npos )
        {
            warnings.push_back( e.text );
        }
    }
    REQUIRE( warnings.size() == 2 );   // シーンとパイプライン(動いていない ui/hud.nui は知らせない)
    CHECK( warnings[ 0 ].find( "game.cpp(1): \"main.nscene\"" ) != std::string::npos );
    CHECK( warnings[ 0 ].find( "\"levels/first.nscene\"" ) != std::string::npos );
    CHECK( warnings[ 1 ].find( "game.cpp(2): \"pipelines/game.nrp\"" ) != std::string::npos );

    // UI のファイル(UI のワークスペースが開く)も付いていく
    CHECK( ui_path == here / "ui/hud.nui" );
    workspace.moved( { { "ui/hud.nui", "screens/hud.nui" } } );
    CHECK( ui_path == here / "screens/hud.nui" );
}

TEST_CASE_FIXTURE( manager_fixture, "editor_workspace: 元に戻すは、アセットのパネルを最後に押した(タブのボタンでアセットの操作をした)ならアセットの履歴、ほかは選んでいる対象" )
{
    std::filesystem::path pipeline;
    editor::editor_workspace workspace( { .documents = documents, .texts = texts, .source_root = ".", .game_files = { &pipeline } } );
    editor::snapshot_history assets( [] { return std::string(); }, []( std::string_view ) {} );
    CHECK( &workspace.current_history( assets ) == &documents.active()->history() );
    workspace.panel_pressed( editor::panels::assets );
    CHECK( workspace.assets_focused() );
    CHECK( &workspace.current_history( assets ) == &assets );
    workspace.panel_pressed( "" );   // タイトルバーなど: 変えない
    CHECK( &workspace.current_history( assets ) == &assets );
    workspace.panel_pressed( "scene" );
    CHECK( &workspace.current_history( assets ) == &documents.active()->history() );
    workspace.focus_assets();   // タブのボタンでアセットの操作をした(ランタイム設定の「ゲームで使う」)
    CHECK( &workspace.current_history( assets ) == &assets );
}

TEST_CASE_FIXTURE( manager_fixture, "document_manager: save は結果をしばらくステータスバーに出し、その後は選んでいる対象の status() に戻る" )
{
    fake_document& a = open( "a.txt" );
    a.edit( "b" );
    CHECK( documents.status().empty() );   // 対象の status()(テストの対象は空)

    a.fail_save = true;
    CHECK_FALSE( documents.save( a ) );
    CHECK( documents.status() == texts.format( "status.save_failed", "a.txt", "書けません" ) );
    CHECK( a.modified() );

    a.fail_save = false;
    CHECK( documents.save( a ) );
    CHECK( documents.status() == texts.format( "status.saved", "a.txt" ) );
    CHECK_FALSE( a.modified() );

    documents.update( 3.1f, false );
    CHECK( documents.status().empty() );
}

TEST_CASE_FIXTURE( manager_fixture, "document_manager: save_all は未保存の対象をすべて保存し、保存できない状態のもの・書けなかったものは残して件数を出す" )
{
    fake_document& a = open( "a.txt" );
    fake_document& b = open( "b.txt" );
    fake_document& c = open( "c.txt" );
    fake_document& d = open( "d.txt" );
    a.edit( "1" );
    b.edit( "2" );
    c.edit( "3" );
    b.fail_save = true;
    c.savable = false;
    CHECK( documents.can_save_all() );

    const editor::save_all_result first = documents.save_all();
    CHECK( first.saved == 1 );
    CHECK( first.not_saved == 2 );
    CHECK( documents.status() == texts.format( "status.saved_all_partly", 1, 2 ) );
    CHECK( a.saves == 1 );
    CHECK( b.saves == 1 );
    CHECK( c.saves == 0 );   // 保存できない状態: 飛ばす
    CHECK( d.saves == 0 );   // 未保存の変更が無い
    CHECK( scene->saves == 0 );
    CHECK_FALSE( a.modified() );
    CHECK( b.modified() );
    CHECK( c.modified() );
    CHECK( documents.can_save_all() );   // b はまだ保存できる

    b.fail_save = false;
    const editor::save_all_result second = documents.save_all();
    CHECK( second.saved == 1 );
    CHECK( second.not_saved == 1 );
    CHECK_FALSE( documents.can_save_all() );   // 残りは保存できない状態の c だけ

    c.savable = true;
    CHECK( documents.save_all().saved == 1 );
    CHECK( documents.status() == texts.format( "status.saved_all", 1 ) );
}

TEST_CASE_FIXTURE( manager_fixture, "document_manager: 未保存が無ければ、ウィンドウはそのまま閉じてよい" )
{
    CHECK( documents.request_close() );   // 未保存が無ければそのまま
}

TEST_CASE_FIXTURE( manager_fixture, "document_manager: ウィンドウを閉じる前に未保存の対象を順に確認する。保存できなければ聞き直し、全部答えたら閉じてよい" )
{
    fake_document& a = open( "a.txt" );
    a.edit( "b" );
    scene->edit( "y" );
    frame();
    a.fail_save = true;

    CHECK_FALSE( documents.request_close() );
    CHECK( dialog.is_open() );
    CHECK( documents.is_active( *scene ) );   // 聞いている対象を選ぶ(シーンから)
    CHECK_FALSE( documents.request_close() );  // 聞いている途中

    frame();
    frame( click_at( center_of( dialog.doc().bounds( dialog.button( 1 ) ) ) ) );   // シーン: 保存しない
    frame();
    CHECK( dialog.is_open() );
    CHECK( documents.is_active( a ) );
    CHECK_FALSE( window_may_close );

    frame( click_at( center_of( dialog.doc().bounds( dialog.button( 0 ) ) ) ) );   // a: 保存(できない)
    frame();
    CHECK( a.saves == 1 );
    CHECK( dialog.is_open() );   // 聞き直す
    CHECK_FALSE( window_may_close );

    a.fail_save = false;
    frame( click_at( center_of( dialog.doc().bounds( dialog.button( 0 ) ) ) ) );
    CHECK( window_may_close );
    CHECK( a.saves == 2 );
    CHECK( documents.request_close() );   // 次の要求は通る
}

TEST_CASE_FIXTURE( manager_fixture, "document_manager: 対象の問いを確認のダイアログで聞き、押したボタンを返す。閉じる確認が始まれば cancel で終える" )
{
    fake_document& a = open( "a.txt" );
    const editor::dialog_desc question{ .title = "上書き", .message = "上書きしますか", .buttons = { "上書き", "キャンセル" }, .accept = 0, .cancel = 1 };
    a.question = question;
    frame();
    CHECK( dialog.is_open() );
    CHECK( documents.questioning() );
    CHECK_FALSE( a.question );
    frame( click_at( center_of( dialog.doc().bounds( dialog.button( 0 ) ) ) ) );
    CHECK( a.answers == std::vector<u32>{ 0 } );
    CHECK_FALSE( documents.questioning() );
    CHECK_FALSE( window_may_close );
    frame();
    CHECK_FALSE( dialog.is_open() );

    a.question = question;   // 聞いている間にウィンドウを閉じる
    frame();
    REQUIRE( documents.questioning() );
    CHECK( documents.request_close() );   // 未保存は無い
    CHECK( a.answers == std::vector<u32>{ 0, 1 } );
    CHECK_FALSE( dialog.is_open() );
}

TEST_CASE( "dock_space: remove_panel で登録ごと消し、saved_layout に saved でないパネルを入れない。confirm_close の × は知らせるだけ" )
{
    ui::text_system text;
    ui::document doc{ text };
    ui::interaction input{ doc };
    ui::dock_space dock{ doc, input, doc.root() };
    dock.add_panel( "scene", "scene" );
    dock.add_panel( "doc.1", "a", { .confirm_close = true, .saved = false } );
    dock.add_panel( "fixed", "fixed", { .closable = false } );
    ui::dock_layout l;
    l.dock( "scene", ui::dock_layout::none, ui::dock_side::center );
    dock.set_layout( std::move( l ) );
    dock.show_beside( "doc.1", "scene" );
    dock.show_beside( "fixed", "missing" );   // 隣が無ければ show() と同じ
    CHECK( dock.layout().group_of( "doc.1" ) == dock.layout().group_of( "scene" ) );
    CHECK( dock.visible( "doc.1" ) );
    CHECK( dock.layout().contains( "fixed" ) );
    CHECK_FALSE( doc.next_sibling( doc.first_child( dock.tab( "fixed" ) ) ).valid() );   // × が無い
    CHECK( dock.saved_layout().panels() == std::vector<std::string>{ "scene", "fixed" } );

    const auto frame = [ & ]( const platform::input_state& s ) {
        input.process( s, {}, 0.016f );
        dock.process();
        doc.update( viewport, 1.0f, 0.016f );
    };
    frame( at( glm::vec2( -10.0f ) ) );
    const ui::rect close = doc.bounds( doc.next_sibling( doc.first_child( dock.tab( "doc.1" ) ) ) );
    frame( click_at( ( close.min + close.max ) * 0.5f ) );
    REQUIRE( dock.close_requests().size() == 1 );
    CHECK( dock.close_requests()[ 0 ] == "doc.1" );
    CHECK( dock.layout().contains( "doc.1" ) );   // まだ閉じない
    frame( at( glm::vec2( -10.0f ) ) );
    CHECK( dock.close_requests().empty() );

    const ui::node content = dock.content( "doc.1" );
    dock.remove_panel( "doc.1" );
    CHECK_FALSE( dock.layout().contains( "doc.1" ) );
    CHECK_FALSE( dock.content( "doc.1" ).valid() );
    CHECK_FALSE( doc.alive( content ) );
    dock.show( "doc.1" );   // 登録が無いので何もしない
    CHECK_FALSE( dock.layout().contains( "doc.1" ) );
}

TEST_CASE_FIXTURE( manager_fixture, "open_workspace_files: ローカライズに入ると文字の表のフォルダを開く(開いてあれば増やさない)。workspace_of は種類を登録したときのワークスペース" )
{
    std::vector<std::filesystem::path> made;
    documents.add_kind(
        editor::strings_asset_type,
        [ & ]( const editor::document_open& o ) -> ne::result<std::unique_ptr<editor::editor_document>> {
            made.push_back( o.file );
            return std::unique_ptr<editor::editor_document>( std::make_unique<fake_document>( std::vector<std::string>{ o.panel }, o.file ) );
        },
        { .workspace = std::string( editor::workspaces::localization ) }, editor::strings_folder_of );
    const std::filesystem::path none;
    const std::filesystem::path folder = std::filesystem::path( "assets" ) / "strings";
    editor::open_workspace_files( documents, editor::workspaces::localization, { .pipeline = none, .ui = none } );   // 無し
    CHECK( made.empty() );
    for( int i = 0; i < 2; ++i )
    {
        editor::open_workspace_files( documents, editor::workspaces::localization, { .pipeline = none, .ui = none, .strings = folder } );
        frame();
    }
    REQUIRE( made.size() == 1 );
    CHECK( made[ 0 ] == folder );
    REQUIRE( documents.open( editor::strings_asset_type, folder / "ja.ntxt" ) );   // .ntxt も同じタブ
    CHECK( made.size() == 1 );

    // 開くワークスペースは種類の登録(document_placement::workspace)から
    CHECK( documents.workspace_of( editor::strings_asset_type ) == editor::workspaces::localization );
    CHECK( documents.workspace_of( "text" ).empty() );   // 決めていない
    CHECK( documents.workspace_of( "nope" ).empty() );   // 知らない種類
}

TEST_CASE_FIXTURE( manager_fixture, "open_workspace_files: UI レイアウトに入ると、UI のタブが無ければゲームの .nui と、その <stylesheet> の .nss を同じ並びに開いて .nui を選ぶ。開いてあれば増やさず、ほかの .nui を開いていれば何もしない" )
{
    const temp_folder temp( "open_game_ui" );
    const std::filesystem::path& here = temp.path();
    std::filesystem::create_directories( here / "ui" );
    std::filesystem::create_directories( here / "shared" );
    std::ofstream( here / "ui/main.nui", std::ios::binary ) << "<stylesheet src=\"main.nss\"/>\n<stylesheet src=\"../shared/base.nss\"/>\n<panel id=\"hud\"/>\n";
    std::ofstream( here / "ui/other.nui", std::ios::binary ) << "<panel/>\n";
    std::vector<std::filesystem::path> made;   // 開いた順
    for( const std::string_view type : { editor::ui_asset_type, editor::style_asset_type } )
    {
        // .nui と .nss は同じタブの並びに(エディタと同じ置き方。無ければインスペクタの下)
        documents.add_kind(
            type,
            [ & ]( const editor::document_open& o ) -> ne::result<std::unique_ptr<editor::editor_document>> {
                made.push_back( o.file );
                return std::unique_ptr<editor::editor_document>( std::make_unique<fake_document>( std::vector<std::string>{ o.panel }, o.file ) );
            },
            { .group = "ui", .neighbor = "inspector", .side = ui::dock_side::bottom, .share = 0.6f } );
    }
    const std::size_t before = documents.size();
    const std::filesystem::path no_pipeline;
    const auto enter_ui = [ & ]( const std::filesystem::path& file ) {
        editor::open_workspace_files( documents, editor::workspaces::ui, { .pipeline = no_pipeline, .ui = file } );
    };

    enter_ui( {} );                         // 無し
    enter_ui( here / "ui/missing.nui" );    // 無いファイル
    const std::filesystem::path nui = here / "ui/main.nui";
    editor::open_workspace_files( documents, editor::workspaces::scene, { .pipeline = no_pipeline, .ui = nui } );   // ほかのワークスペースは何も開かない
    CHECK( documents.size() == before );

    enter_ui( nui );
    frame();
    REQUIRE( made.size() == 3 );
    CHECK( made[ 0 ] == ( here / "ui/main.nss" ).lexically_normal() );
    CHECK( made[ 1 ] == ( here / "shared/base.nss" ).lexically_normal() );
    CHECK( made[ 2 ] == nui );
    CHECK( documents.active()->file() == nui );   // .nui を選ぶ
    {
        const ui::dock_layout& layout = dock.layout();
        const auto group = [ & ]( const std::filesystem::path& file ) { return layout.group_of( documents.find( file )->panels().front() ); };
        CHECK( group( nui ) == group( ( here / "ui/main.nss" ).lexically_normal() ) );   // 同じタブの並び
        CHECK( group( nui ) == group( ( here / "shared/base.nss" ).lexically_normal() ) );
        CHECK( group( nui ) != layout.group_of( "inspector" ) );                          // インスペクタの下に分けて
    }

    // 開いてあれば増やさず、.nui のタブを選び直す
    open( "a.txt" );
    CHECK( documents.active()->file() == "a.txt" );
    enter_ui( nui );
    frame();
    CHECK( made.size() == 3 );
    CHECK( documents.active()->file() == nui );

    // 閉じたら、入り直したときにまた開く。ほかの .nui を開いていれば何もしない
    for( const std::filesystem::path& file : { nui, ( here / "ui/main.nss" ).lexically_normal(), ( here / "shared/base.nss" ).lexically_normal() } )
    {
        REQUIRE( documents.find( file ) != nullptr );
        CHECK( documents.discard( *documents.find( file ) ) );
    }
    frame();
    REQUIRE( documents.open( editor::ui_asset_type, here / "ui/other.nui" ) );
    frame();
    enter_ui( nui );
    CHECK( made.size() == 4 );   // other.nui だけ
    CHECK( documents.active()->file() == here / "ui/other.nui" );

    // レンダーパイプラインに入ると、パイプラインのタブが無ければゲームのパイプラインを開く(入り直しても増やさない)
    const std::filesystem::path pipeline = here / "pipelines/game.nrp";
    documents.add_kind( app::pipeline_asset_type, [ & ]( const editor::document_open& o ) -> ne::result<std::unique_ptr<editor::editor_document>> {
        made.push_back( o.file );
        return std::unique_ptr<editor::editor_document>( std::make_unique<fake_document>( std::vector<std::string>{ o.panel }, o.file ) );
    } );
    for( int i = 0; i < 2; ++i )
    {
        editor::open_workspace_files( documents, editor::workspaces::pipeline, { .pipeline = pipeline, .ui = nui } );
        frame();
    }
    REQUIRE( made.size() == 5 );
    CHECK( made.back() == pipeline );
    CHECK( documents.active()->file() == pipeline );
}
