// エディタの外枠(engine/src/editor/editor_shell.h): 既定の配置、表示メニューでパネルを閉じて戻す、配置をファイルに残して次に読む、
// シーンの中身の上だけ 3D の画面にポインタを渡す、インスペクタの四角、タイトルバーのボタン。フォントを読まないので字の幅は 0。

#include "editor/editor_menu.h"
#include "editor/editor_shell.h"
#include "ne/editor/editor_texts.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/icons.h"
#include "support/pointer_input.h"
#include "support/read_file.h"
#include "support/temp_folder.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>

using namespace ne;
using namespace ne::test;
using editor::editor_command;

namespace
{
    constexpr glm::vec2 viewport( 1200.0f, 800.0f );

    struct shell_fixture
    {
        shell_fixture()
        {
            editor::add_editor_texts( texts );
            texts.set_language( "ja" );
            make();
        }
        ~shell_fixture() { shell.reset(); }

        void make()
        {
            shell.reset();
            shell = std::make_unique<editor::editor_shell>( text, texts, folder / "editor_layout.txt" );
            frame();
        }

        void frame( const platform::input_state& input = at( glm::vec2( -10.0f ) ) )
        {
            shell->begin_frame( input, 0.016f );
            shell->end_frame( viewport, 1.0f, {} );
        }

        glm::vec2 center_of( const ui::rect& r ) const { return ( r.min + r.max ) * 0.5f; }

        const test::temp_folder folder{ "editor_shell" };
        ui::text_system text;
        editor::text_catalog texts;
        std::unique_ptr<editor::editor_shell> shell;
    };
}

TEST_CASE_FIXTURE( shell_fixture, "editor_shell: 既定の配置はヒエラルキー・シーン(とゲーム)・インスペクタ、下にコンソールとアセット" )
{
    ui::dock_space& dock = shell->dock();
    for( const std::string_view id : { editor::panels::scene, editor::panels::game, editor::panels::hierarchy, editor::panels::inspector,
                                       editor::panels::console, editor::panels::assets } )
    {
        CHECK( dock.shown( id ) );
    }
    CHECK( dock.visible( editor::panels::scene ) );
    CHECK( dock.visible( editor::panels::console ) );
    const ui::rect scene_rect = dock.content_bounds( editor::panels::scene );
    const ui::rect hierarchy = dock.content_bounds( editor::panels::hierarchy );
    const ui::rect inspector = dock.content_bounds( editor::panels::inspector );
    const ui::rect console = dock.content_bounds( editor::panels::console );
    CHECK( hierarchy.max.x < scene_rect.min.x );
    CHECK( scene_rect.max.x < inspector.min.x );
    CHECK( scene_rect.max.y < console.min.y );
    CHECK( scene_rect.min.y >= 36.0f + 32.0f );                          // タイトルバーとワークスペースのタブの下
    CHECK( inspector.max.y <= viewport.y - 24.0f + 0.5f );         // ステータスバーの上
    REQUIRE( shell->inspector_area() );
    CHECK( shell->inspector_area()->min.x == doctest::Approx( inspector.min.x ) );
}

TEST_CASE_FIXTURE( shell_fixture, "editor_shell: シーンの中身の上だけ 3D の画面にポインタを渡す" )
{
    const ui::rect scene_rect = shell->dock().content_bounds( editor::panels::scene );
    frame( at( center_of( scene_rect ) ) );
    CHECK( shell->scene_pointer() );
    frame( at( center_of( shell->dock().content_bounds( editor::panels::hierarchy ) ) ) );
    CHECK_FALSE( shell->scene_pointer() );
    frame( at( glm::vec2( 600.0f, 10.0f ) ) );   // タイトルバー
    CHECK_FALSE( shell->scene_pointer() );
}

TEST_CASE_FIXTURE( shell_fixture, "editor_shell: パネルを閉じて戻す・配置をファイルに残して次に読む・既定に戻す" )
{
    shell->toggle_panel( editor::panels::inspector );
    frame();
    CHECK_FALSE( shell->dock().shown( editor::panels::inspector ) );
    CHECK_FALSE( shell->inspector_area() );
    const std::string saved = shell->dock().layout().save();
    {
        std::ifstream file( folder / "editor_layout.txt" );
        std::string line;
        std::getline( file, line );
        CHECK( line == "workspace scene" );
        std::getline( file, line );
        CHECK( line == saved );
    }
    make();   // 開き直す
    CHECK( shell->dock().layout().save() == saved );
    shell->toggle_panel( editor::panels::inspector );
    frame();
    CHECK( shell->dock().shown( editor::panels::inspector ) );
    CHECK( shell->dock().content_bounds( editor::panels::inspector ).max.x == doctest::Approx( viewport.x ) );   // 前の場所(右)
    shell->toggle_panel( editor::panels::hierarchy );
    shell->reset_layout();
    frame();
    CHECK( shell->dock().shown( editor::panels::hierarchy ) );

    // 壊れたファイルは既定の配置
    std::ofstream( folder / "editor_layout.txt" ) << "(tabs";
    make();
    CHECK( shell->dock().shown( editor::panels::hierarchy ) );
    CHECK( shell->dock().visible( editor::panels::scene ) );
}

TEST_CASE_FIXTURE( shell_fixture, "editor_shell: 境界線のドラッグ中は配置を残さず、離したときに 1 度だけ残す" )
{
    const auto read_file = [ & ] { return test::read_text( folder / "editor_layout.txt" ); };
    std::filesystem::remove( folder / "editor_layout.txt" );
    ui::dock_space& dock = shell->dock();
    const ui::node bar = dock.splitter( dock.layout().root() );
    REQUIRE( bar.valid() );
    const glm::vec2 grab = center_of( shell->doc().bounds( bar ) );
    const std::string before = dock.layout().save();
    frame( press_at( grab ) );
    for( int i = 1; i <= 4; ++i )
    {
        frame( held_at( grab + glm::vec2( static_cast<float>( i ) * 10.0f ) ) );
    }
    CHECK( dock.layout().save() != before );   // 動いている
    CHECK_FALSE( std::filesystem::exists( folder / "editor_layout.txt" ) );
    frame( release_at( grab + glm::vec2( 40.0f ) ) );
    frame();
    const std::string written = read_file();
    CHECK( written.find( dock.layout().save() ) != std::string::npos );   // 離した後の配置

    // ドラッグの途中で閉じても、最後の配置を残す
    std::filesystem::remove( folder / "editor_layout.txt" );
    const glm::vec2 again = center_of( shell->doc().bounds( bar ) );
    frame( press_at( again ) );
    frame( held_at( again - glm::vec2( 30.0f ) ) );
    frame( held_at( again - glm::vec2( 60.0f ) ) );
    const std::string dragged = dock.layout().save();
    CHECK_FALSE( std::filesystem::exists( folder / "editor_layout.txt" ) );
    shell.reset();
    CHECK( read_file().find( dragged ) != std::string::npos );
}

TEST_CASE_FIXTURE( shell_fixture, "editor_shell: タイトルバーのボタンでギズモの向きを選ぶ。再生のボタンはまだ押せない" )
{
    shell->set_gizmo( editor::gizmo_mode::translate, editor::gizmo_space::world );
    frame();
    const ui::node rotate = shell->tool_button( editor_command::gizmo_rotate );
    REQUIRE( rotate );
    // タイトルバーは自分の document(ui::title_bar)。押す位置はその document の並べた結果から
    frame( click_at( center_of( shell->bar_doc().bounds( rotate ) ) ) );
    REQUIRE( shell->commands().size() == 1 );
    CHECK( shell->commands()[ 0 ].command == editor_command::gizmo_rotate );
    frame( click_at( center_of( shell->bar_doc().bounds( shell->tool_button( editor_command::play ) ) ) ) );
    CHECK( shell->commands().empty() );
}

TEST_CASE_FIXTURE( shell_fixture, "editor_shell: シーンの中身の範囲に 3D の画像を出し、ゲームのタブを選ぶと範囲は無い" )
{
    REQUIRE( shell->scene_area() );
    const ui::rect area = *shell->scene_area();
    CHECK( area.min == shell->dock().content_bounds( editor::panels::scene ).min );
    shell->set_scene_image( 42, area.size() );
    frame();
    ui::draw_list list;
    shell->paint( list );
    const auto found = std::ranges::find_if( list.primitives(), []( const shader::ui_primitive& p ) {
        return p.kind == shader::ui_kind_image && p.texture == 42;
    } );
    REQUIRE( found != list.primitives().end() );
    CHECK( found->rect.x == doctest::Approx( area.min.x ) );
    CHECK( found->rect.w == doctest::Approx( area.max.y ) );

    shell->dock().show( editor::panels::game );
    frame();
    CHECK_FALSE( shell->scene_area() );   // 隠れたパネルには描かない
    shell->dock().show( editor::panels::scene );
    frame();
    CHECK( shell->scene_area() );
}

TEST_CASE_FIXTURE( shell_fixture, "editor_shell: 再生のボタンはプレイしている間は一時停止のアイコン。ボタンは再生と停止の 2 つ" )
{
    const ui::node play = shell->tool_button( editor_command::play );
    REQUIRE( play );
    CHECK_FALSE( shell->tool_button( editor_command::pause ) );
    REQUIRE( shell->tool_button( editor_command::stop ) );
    const ui::document& bar = shell->bar_doc();
    const ui::node play_icon = bar.first_child( play );
    const ui::node pause_icon = bar.next_sibling( play_icon );
    REQUIRE( pause_icon );
    const auto shows_pause = [ & ] { return !bar.has_class( pause_icon, "tool-hidden" ) && bar.has_class( play_icon, "tool-hidden" ); };

    shell->set_play_state( true, false, false );   // 編集中
    frame();
    CHECK_FALSE( shows_pause() );
    frame( click_at( center_of( bar.bounds( play ) ) ) );
    REQUIRE( shell->commands().size() == 1 );
    CHECK( shell->commands()[ 0 ].command == editor_command::play );

    shell->set_play_state( true, true, false );   // プレイしている
    frame();
    CHECK( shows_pause() );
    CHECK( bar.has_class( play, "active" ) );
    shell->set_play_state( true, true, true );    // 一時停止
    frame();
    CHECK_FALSE( shows_pause() );
    CHECK_FALSE( bar.has_class( play, "active" ) );
}

TEST_CASE_FIXTURE( shell_fixture, "editor_shell: FPS は渡したときだけ出す(エディタはプレイしている間だけ渡す)" )
{
    ui::document& doc = shell->doc();
    shell->set_status( "", std::nullopt );
    CHECK( doc.has_class( shell->status_fps(), "status-hidden" ) );
    shell->set_status( "", 59.6f );
    CHECK_FALSE( doc.has_class( shell->status_fps(), "status-hidden" ) );
    CHECK( doc.text( shell->status_fps() ).find( "60" ) != std::string::npos );
    shell->set_status( "", std::nullopt );
    CHECK( doc.has_class( shell->status_fps(), "status-hidden" ) );
}

TEST_CASE_FIXTURE( shell_fixture, "editor_shell: 進み具合(アセットの変換)は渡したときだけ、バーの幅を ％ で、文字と一緒に出す" )
{
    ui::document& doc = shell->doc();
    CHECK( doc.has_class( shell->status_progress(), "status-hidden" ) );
    shell->set_progress( 0.42f, "変換中 1/2 box.gltf" );
    frame();
    CHECK_FALSE( doc.has_class( shell->status_progress(), "status-hidden" ) );
    const ui::length filled = doc.layout( shell->status_progress_fill() ).width;
    CHECK( filled.kind == ui::length::unit::percent );
    CHECK( filled.value == doctest::Approx( 42.0f ) );
    const ui::rect track = doc.bounds( doc.parent( shell->status_progress_fill() ) );
    const ui::rect bar = doc.bounds( shell->status_progress_fill() );
    CHECK( bar.max.x - bar.min.x == doctest::Approx( ( track.max.x - track.min.x ) * 0.42f ).epsilon( 0.02 ) );
    CHECK( doc.text( shell->status_progress_text() ) == "変換中 1/2 box.gltf" );
    shell->set_progress( 1.5f, "" );   // 1 を超えない
    frame();
    CHECK( doc.layout( shell->status_progress_fill() ).width.value == doctest::Approx( 100.0f ) );
    shell->set_progress( std::nullopt, "" );
    CHECK( doc.has_class( shell->status_progress(), "status-hidden" ) );
}

TEST_CASE_FIXTURE( shell_fixture, "editor_shell: ワークスペースのタブで切り替え、配置はワークスペースごとに残す。見出しの無い配置のファイルは読まない" )
{
    CHECK( shell->workspace() == editor::workspaces::scene );
    ui::dock_space& dock = shell->dock();

    // タブを押すと頼み(切り替えはエディタが set_workspace())
    const ui::rect tab = shell->doc().bounds( shell->workspace_tab( editor::workspaces::pipeline ) );
    frame( click_at( center_of( tab ) ) );
    REQUIRE( std::ranges::any_of( shell->commands(), []( const editor::editor_action& a ) {
        return a.command == editor_command::switch_workspace && a.workspace == editor::workspaces::pipeline;
    } ) );
    CHECK( shell->workspace() == editor::workspaces::scene );

    // レンダーパイプライン: ゲーム、下に GPU プロファイラとコンソール
    shell->set_workspace( editor::workspaces::pipeline );
    frame();
    CHECK( shell->workspace() == editor::workspaces::pipeline );
    CHECK( shell->doc().has_class( shell->workspace_tab( editor::workspaces::pipeline ), "active" ) );
    CHECK_FALSE( shell->doc().has_class( shell->workspace_tab( editor::workspaces::scene ), "active" ) );
    CHECK( dock.visible( editor::panels::game ) );
    CHECK( dock.visible( editor::panels::profiler ) );
    CHECK( dock.shown( editor::panels::console ) );
    CHECK_FALSE( dock.shown( editor::panels::hierarchy ) );
    CHECK_FALSE( dock.shown( editor::panels::scene ) );
    CHECK( dock.content_bounds( editor::panels::game ).max.y < dock.content_bounds( editor::panels::profiler ).min.y );
    shell->toggle_panel( editor::panels::console );   // このワークスペースだけ
    frame();

    // シーンに戻すと前の配置(コンソールはある)。UI レイアウトは準備中のパネル
    shell->set_workspace( editor::workspaces::scene );
    frame();
    CHECK( dock.shown( editor::panels::hierarchy ) );
    CHECK( dock.shown( editor::panels::console ) );
    shell->set_workspace( editor::workspaces::ui );
    frame();
    CHECK( dock.visible( editor::panels::assets ) );   // 開いた UI のファイルはその上に並ぶ
    CHECK_FALSE( dock.shown( editor::panels::scene ) );

    // 開き直すとシーンから。レンダーパイプラインの配置は残っている
    make();
    CHECK( shell->workspace() == editor::workspaces::scene );
    CHECK( shell->dock().shown( editor::panels::hierarchy ) );
    shell->set_workspace( editor::workspaces::pipeline );
    frame();
    CHECK( shell->dock().shown( editor::panels::profiler ) );
    CHECK_FALSE( shell->dock().shown( editor::panels::console ) );
    shell->reset_layout();   // 今のワークスペースだけ既定に
    frame();
    CHECK( shell->dock().shown( editor::panels::console ) );

    // 見出しの無い行は読まない(既定の配置)
    std::ofstream( folder / "editor_layout.txt" ) << "(tabs 0 inspector)\n";
    make();
    CHECK( shell->dock().shown( editor::panels::inspector ) );
    CHECK( shell->dock().shown( editor::panels::hierarchy ) );
    shell->set_workspace( editor::workspaces::pipeline );
    frame();
    CHECK( shell->dock().shown( editor::panels::profiler ) );   // ほかは既定
}

TEST_CASE_FIXTURE( shell_fixture, "editor_shell: 表示メニューはワークスペースごとの子のメニュー。マークはそのワークスペースの配置" )
{
    const auto view_menu = [ & ]() -> const std::vector<ui::menu_item>& {
        const auto& bar = shell->menu().items();
        REQUIRE( bar.size() == 3 );
        return bar[ 2 ].items;   // ファイル・編集・表示
    };
    const auto find = [ & ]( const std::vector<ui::menu_item>& items, std::string_view key ) -> const ui::menu_item* {
        for( const ui::menu_item& i : items )
        {
            if( i.label == texts( key ) )
            {
                return &i;
            }
        }
        return nullptr;
    };
    {
        const std::vector<ui::menu_item>& view = view_menu();
        const ui::menu_item* scene_item = find( view, "workspace.scene" );
        const ui::menu_item* pipeline = find( view, "workspace.pipeline" );
        const ui::menu_item* layout = find( view, "workspace.ui" );
        REQUIRE( scene_item );
        REQUIRE( pipeline );
        REQUIRE( layout );
        CHECK( scene_item->has_submenu() );
        REQUIRE( find( scene_item->children, "panel.hierarchy" ) );
        CHECK( find( scene_item->children, "panel.hierarchy" )->checked );
        CHECK( find( scene_item->children, "menu.reset_layout" ) );
        CHECK_FALSE( find( scene_item->children, "panel.profiler" ) );   // そのワークスペースのパネルだけ
        REQUIRE( find( pipeline->children, "panel.profiler" ) );
        CHECK( find( pipeline->children, "panel.profiler" )->checked );   // 選んでいなくても、覚えている配置で
        CHECK_FALSE( find( pipeline->children, "panel.hierarchy" ) );
        CHECK( find( layout->children, "panel.assets" ) );
        CHECK_FALSE( find( layout->children, "panel.profiler" ) );
        CHECK( find( view, "menu.frame_selected" ) );
        CHECK_FALSE( find( view, "menu.reset_layout" ) );   // 既定に戻すは子のメニューに
    }

    // パネルを閉じると、そのワークスペースのマークだけが外れる
    shell->toggle_panel( editor::panels::console );
    frame();
    {
        const std::vector<ui::menu_item>& view = view_menu();
        CHECK_FALSE( find( find( view, "workspace.scene" )->children, "panel.console" )->checked );
        CHECK( find( find( view, "workspace.pipeline" )->children, "panel.console" )->checked );
    }
}

TEST_CASE( "editor_workspaces: 配置のファイルはワークスペースごと。見出しの無い行と知らないワークスペースは読み飛ばす" )
{
    ui::dock_layout scene_layout;
    scene_layout.dock( editor::panels::scene, ui::dock_layout::none, ui::dock_side::center );
    ui::dock_layout pipeline;
    pipeline.dock( editor::panels::profiler, ui::dock_layout::none, ui::dock_side::center );
    const editor::workspace_layout written[] = { { .workspace = "scene", .layout = scene_layout }, { .workspace = "pipeline", .layout = pipeline } };
    const std::string text = editor::write_workspace_layouts( written );

    const editor::workspace_layouts_read read = editor::read_workspace_layouts( text + "workspace future\n(tabs 0 scene)\n" );
    REQUIRE( read.layouts.size() == 2 );
    CHECK( read.layouts[ 0 ].workspace == "scene" );
    CHECK( read.layouts[ 0 ].layout == scene_layout );
    CHECK( read.layouts[ 1 ].workspace == "pipeline" );
    CHECK( read.layouts[ 1 ].layout == pipeline );
    CHECK( read.errors.empty() );

    const editor::workspace_layouts_read headless = editor::read_workspace_layouts( scene_layout.save() + "\r\n" + text );   // 見出しの前の行
    CHECK( headless.layouts.size() == 2 );
    CHECK( headless.errors.empty() );
    CHECK( editor::read_workspace_layouts( "workspace scene\n(tabs\n" ).errors.size() == 1 );

    // 表: どのワークスペースも既定の配置に自分のパネルを置く
    for( const editor::workspace_info& w : editor::workspace_table() )
    {
        const ui::dock_layout l = w.default_layout();
        CHECK_FALSE( l.empty() );
        for( const std::string& panel : l.panels() )
        {
            CHECK( !editor::panel_title( panel ).empty() );
        }
    }
    CHECK( editor::find_workspace( "pipeline" ) );
    REQUIRE( editor::find_workspace( editor::workspaces::localization ) );
    CHECK( editor::find_workspace( editor::workspaces::localization )->icon == "globe" );
    CHECK_FALSE( editor::find_workspace( "nope" ) );
}

TEST_CASE( "editor_workspaces: アセットの種類ごとの 9 つ(Ctrl+1〜9 の順)。マテリアル・入力・ランタイム設定は自分のワークスペース" )
{
    const auto table = editor::workspace_table();
    const std::string_view order[] = { editor::workspaces::scene,  editor::workspaces::pipeline, editor::workspaces::ui, editor::workspaces::localization,
                                       editor::workspaces::audio,  editor::workspaces::model,     editor::workspaces::material,  editor::workspaces::input,
                                       editor::workspaces::runtime };
    REQUIRE( table.size() == std::size( order ) );
    for( std::size_t i = 0; i < table.size(); ++i )
    {
        CHECK( table[ i ].id == order[ i ] );
        CHECK( ui::find_icon( table[ i ].icon ) );   // アイコンがある
    }
    CHECK( table[ 6 ].icon == "material" );
    CHECK( table[ 7 ].icon == "gamepad" );
    CHECK( table[ 8 ].icon == "settings" );
    // 入力はプレイしながら値を見る: ゲームのパネルがある
    const ui::dock_layout input = table[ 7 ].default_layout();
    const auto panel_names = input.panels();
    CHECK( std::ranges::find( panel_names, std::string( editor::panels::game ) ) != panel_names.end() );
}

TEST_CASE_FIXTURE( shell_fixture, "editor_shell: 未保存のタブのあるワークスペースは題の前に ●" )
{
    const auto title = [ & ]( std::string_view id ) { return shell->doc().text( shell->doc().next_sibling( shell->doc().first_child( shell->workspace_tab( id ) ) ) ); };
    CHECK( title( editor::workspaces::material ) == texts( "workspace.material" ) );
    shell->set_workspace_modified( editor::workspaces::material, true );
    CHECK( shell->workspace_modified( editor::workspaces::material ) );
    CHECK_FALSE( shell->workspace_modified( editor::workspaces::scene ) );
    CHECK( title( editor::workspaces::material ) == std::format( "● {}", texts( "workspace.material" ) ) );
    shell->set_workspace_modified( editor::workspaces::material, false );
    CHECK( title( editor::workspaces::material ) == texts( "workspace.material" ) );
}

TEST_CASE( "build_editor_menu: 保存の項目は対象の名前入り(無ければ「保存」)" )
{
    editor::text_catalog texts;
    editor::add_editor_texts( texts );
    editor::editor_menu_state state;
    std::vector<editor::editor_action> actions;
    CHECK( editor::build_editor_menu( state, texts, actions )[ 0 ].items[ 0 ].label == texts( "menu.save" ) );
    state.file = { .save = true, .save_target = "Stone.nmat" };
    const ui::menu_item save = editor::build_editor_menu( state, texts, actions )[ 0 ].items[ 0 ];
    CHECK( save.label == texts.format( "menu.save_named", "Stone.nmat" ) );
    CHECK( save.enabled );
    CHECK( actions[ save.id - 1 ].command == editor_command::save_document );
}

TEST_CASE( "build_editor_menu: 項目の id は頼みの番号 + 1。元に戻すは操作の名前(無ければ使えない)。表示はワークスペースごとにパネルのマーク" )
{
    editor::text_catalog texts;
    editor::add_editor_texts( texts );
    const editor::workspace_info* pipeline = editor::find_workspace( editor::workspaces::pipeline );
    REQUIRE( pipeline );
    editor::editor_menu_state state{ .has_selection = false, .undo = "移動", .redo = "" };
    state.workspaces.push_back( { .info = pipeline, .shown = std::vector<bool>( pipeline->panels.size(), false ) } );
    state.workspaces[ 0 ].shown[ 1 ] = true;
    std::vector<editor::editor_action> actions;
    const std::vector<ui::menu_bar_item> menu = editor::build_editor_menu( state, texts, actions );
    REQUIRE( menu.size() == 3 );
    const ui::menu_item& undo = menu[ 1 ].items[ 0 ];
    CHECK( undo.label == "移動" );
    CHECK( undo.enabled );
    CHECK_FALSE( menu[ 1 ].items[ 1 ].enabled );   // やり直せない
    CHECK_FALSE( menu[ 1 ].items[ 3 ].enabled );   // 選んでいなければ切り取れない
    REQUIRE( undo.id >= 1 );
    CHECK( actions[ undo.id - 1 ].command == editor_command::undo );

    const ui::menu_item& sub = menu[ 2 ].items[ 0 ];
    REQUIRE( sub.has_submenu() );
    CHECK_FALSE( sub.children[ 0 ].checked );
    CHECK( sub.children[ 1 ].checked );
    const editor::editor_action& toggle = actions[ sub.children[ 1 ].id - 1 ];
    CHECK( toggle.command == editor_command::toggle_panel );
    CHECK( toggle.panel == pipeline->panels[ 1 ] );
    CHECK( toggle.workspace == editor::workspaces::pipeline );

    std::vector<editor::editor_action> again;
    CHECK( editor::build_editor_menu( state, texts, again ) == menu );   // 同じ状態なら同じ中身(メニューバーは作り直さない)
}

TEST_CASE( "build_editor_menu: ナビゲーションのメニューは nav のコンポーネントがあるときだけ。焼く・表示と経路のマーク" )
{
    editor::text_catalog texts;
    editor::add_editor_texts( texts );
    editor::editor_menu_state state;
    std::vector<editor::editor_action> actions;
    CHECK( editor::build_editor_menu( state, texts, actions ).size() == 3 );

    state.navigation = { .available = true, .bake = false, .shown = true, .path = false, .agents = true };
    const std::vector<ui::menu_bar_item> menu = editor::build_editor_menu( state, texts, actions );
    REQUIRE( menu.size() == 4 );
    const std::vector<ui::menu_item>& items = menu[ 3 ].items;
    REQUIRE( items.size() == 5 );
    CHECK_FALSE( items[ 0 ].enabled );   // プレイしている間は焼けない
    CHECK( actions[ items[ 0 ].id - 1 ].command == editor_command::bake_nav_mesh );
    CHECK( items[ 2 ].checked );
    CHECK( actions[ items[ 2 ].id - 1 ].command == editor_command::toggle_nav_mesh );
    CHECK( items[ 3 ].checked );
    CHECK( actions[ items[ 3 ].id - 1 ].command == editor_command::toggle_nav_agents );
    CHECK_FALSE( items[ 4 ].checked );
    CHECK( actions[ items[ 4 ].id - 1 ].command == editor_command::toggle_nav_path );
}
