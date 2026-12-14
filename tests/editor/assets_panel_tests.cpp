// エディタのアセットのパネル(engine/src/editor/assets_panel.h): フォルダの木と中身、検索と種類、選択と下のフィールド、メニュー、
// 置く頼み(ダブルクリック・ドラッグ)、シーンに落とす位置、ヒエラルキーへ落とす(hierarchy_panel::place_external)

#include "editor/asset_path.h"
#include "editor/assets_panel.h"
#include "editor/editor_shell.h"
#include "editor/hierarchy_panel.h"
#include "ne/asset/asset_database.h"
#include "ne/core/math.h"
#include "ne/core/utf8.h"
#include "ne/editor/editor_texts.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"
#include "ne/ui/world_panel.h"
#include "support/pointer_input.h"
#include "support/ui_input.h"
#include "support/test_assets.h"

#include <doctest/doctest.h>

#include <glm/gtc/matrix_transform.hpp>

#include <format>
#include <memory>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::test;

namespace
{
    constexpr glm::vec2 viewport( 1200.0f, 800.0f );

    glm::vec2 center( const ui::rect& r ) { return ( r.min + r.max ) * 0.5f; }

    const guid box_id{ 7, 1 };
    const guid lamp_id{ 7, 2 };
    const guid wood_id{ 7, 3 };
    const guid logo_id{ 7, 4 };

    asset::asset_database make_database( const temp_folder& folder )
    {
        const std::string manifest = std::format( "{}\tmesh\tbox.nmesh\tmodels/box.glb\n"
                                                  "{}\tscene\tlamp.nscene\tmodels/props/lamp.nscene\n"
                                                  "{}\ttexture\twood.ntex\ttextures/wood.png\n"
                                                  "{}\ttexture\tlogo.ntex\tLogo.png\n",
                                                  box_id.to_string(), lamp_id.to_string(), wood_id.to_string(), logo_id.to_string() );
        folder.write( "asset_manifest.txt", std::as_bytes( std::span( manifest ) ) );
        auto loaded = asset::asset_database::load( folder.path() );
        REQUIRE( loaded );
        return std::move( loaded ).value();
    }

    struct assets_fixture
    {
        assets_fixture() : database( make_database( folder ) )
        {
            editor::add_editor_texts( texts );
            texts.set_language( "ja" );
            shell = std::make_unique<editor::editor_shell>( text, texts, std::filesystem::path() );
            panel = std::make_unique<editor::assets_panel>( editor::assets_context{
                .doc = shell->doc(),
                .input = shell->input(),
                .root = shell->root(),
                .content = shell->panel_content( editor::panels::assets ),
                .texts = texts,
                .assets = &database,
                .clipboard = &clipboard,
                .source_root = std::filesystem::path( "/src/game" ),
                .reveal = [ this ]( const std::filesystem::path& p ) {
                    revealed.push_back( p );
                    return true;
                } } );
            settle();
            shell->show_panel( editor::panels::assets );   // コンソールと同じタブの組
            settle();
        }
        ~assets_fixture()
        {
            panel.reset();
            shell.reset();
        }

        void frame( const platform::input_state& input = at( glm::vec2( -10.0f ) ) )
        {
            shell->begin_frame( input, 0.016f );
            panel->process( { .raw = input, .input = shell->layer_input(), .delta_time = 0.016f, .selected = selected } );
            shell->end_frame( viewport, 1.0f, {} );
        }
        void settle()
        {
            frame();
            frame();
        }
        // 並べているもの(木は字下げ、フォルダは [ ])
        std::vector<std::string> names() const
        {
            std::vector<std::string> out;
            for( const editor::asset_row& r : panel->rows() )
            {
                const std::string label = r.entry ? std::string( editor::asset_path::name( r.entry->source ) )
                                                   : "[" + ( r.folder.empty() ? std::string( "assets" ) : std::string( editor::asset_path::name( r.folder ) ) ) + "]";
                out.push_back( std::string( r.depth * 2, ' ' ) + label );
            }
            return out;
        }
        std::optional<u32> index_of( std::string_view label ) const
        {
            const std::vector<std::string> list = names();
            for( u32 i = 0; i < list.size(); ++i )
            {
                if( list[ i ].find_first_not_of( ' ' ) != std::string::npos && list[ i ].substr( list[ i ].find_first_not_of( ' ' ) ) == label )
                {
                    return i;
                }
            }
            return std::nullopt;
        }
        glm::vec2 point_of( std::string_view label )
        {
            const std::optional<u32> index = index_of( label );
            REQUIRE_MESSAGE( index, label );
            const ui::node n = panel->row_node( *index );
            REQUIRE( n.valid() );
            return center( shell->doc().bounds( n ) ) + glm::vec2( panel->view() == editor::asset_view::tree ? 30.0f : 0.0f, 0.0f );
        }
        void double_click( glm::vec2 p )
        {
            platform::input_state twice = click_at( p );
            twice.pointer_events.push_back( { platform::mouse_button::left, true, p } );
            twice.pointer_events.push_back( { platform::mouse_button::left, false, p } );
            frame( twice );
            settle();
        }
        void wait()
        {
            for( int i = 0; i < 60; ++i )
            {
                frame();   // ダブルクリックにしない
            }
        }

        temp_folder folder;
        asset::asset_database database;
        ui::text_system text;
        editor::text_catalog texts;
        fake_clipboard clipboard;
        std::vector<std::filesystem::path> revealed;
        std::unique_ptr<editor::editor_shell> shell;
        editor::selection selected;   // パネルは使わない(editor_frame に要る)
        std::unique_ptr<editor::assets_panel> panel;
    };
}

TEST_CASE_FIXTURE( assets_fixture, "assets_panel: 木はフォルダの下に子フォルダとアセットを並べ、▸ とダブルクリックで開閉する" )
{
    CHECK( names() == std::vector<std::string>{ "[assets]", "  [models]", "  [textures]", "  Logo.png" } );

    panel->open_folder( "models/props" );   // 先祖を開いて選ぶ
    settle();
    CHECK( names() == std::vector<std::string>{ "[assets]", "  [models]", "    [props]", "    box.glb", "  [textures]", "  Logo.png" } );
    REQUIRE( panel->selected() );
    CHECK( *panel->selected() == *index_of( "[props]" ) );

    // ▸ で開く
    const ui::node props = panel->row_node( *index_of( "[props]" ) );
    frame( click_at( center( shell->doc().bounds( shell->doc().first_child( props ) ) ) ) );
    settle();
    CHECK( names() == std::vector<std::string>{ "[assets]", "  [models]", "    [props]", "      lamp.nscene", "    box.glb", "  [textures]", "  Logo.png" } );
    // フォルダのダブルクリックで閉じる
    wait();
    double_click( point_of( "[models]" ) );
    CHECK( names() == std::vector<std::string>{ "[assets]", "  [models]", "  [textures]", "  Logo.png" } );
}

TEST_CASE_FIXTURE( assets_fixture, "assets_panel: 検索は全部のフォルダから名前で探して平らに並べ、種類で絞る" )
{
    frame( click_at( center( shell->doc().bounds( panel->search().box() ) ) ) );
    settle();
    platform::input_state typed = at( glm::vec2( -10.0f ) );
    typed.text_events.push_back( { .type = platform::text_event::kind::text, .text = "O" } );   // 英字は大文字と小文字を区別しない
    frame( typed );
    settle();
    CHECK( names() == std::vector<std::string>{ "Logo.png", "box.glb", "wood.png" } );
    CHECK( panel->typing() );

    panel->set_type_filter( "texture" );
    settle();
    CHECK( names() == std::vector<std::string>{ "Logo.png", "wood.png" } );
    CHECK( shell->doc().has_class( panel->type_button(), "on" ) );

    // 種類のメニュー: すべての種類・区切り・scene・mesh・texture(名前の順)
    frame( click_at( center( shell->doc().bounds( panel->type_button() ) ) ) );
    settle();
    REQUIRE( panel->menu().is_open() );
    const ui::node all = menu_row_labeled( panel->menu(), 0, texts( "assets.type_all" ) );
    REQUIRE( all.valid() );
    frame( click_at( menu_row_center( panel->menu(), all ) ) );
    settle();
    CHECK( panel->type_filter().empty() );
    CHECK( names().size() == 3 );
}

TEST_CASE_FIXTURE( assets_fixture, "assets_panel: セルは今いるフォルダの中身。フォルダのダブルクリックで中へ、パンくずで上へ。見せ方は切り替えたときに知らせる" )
{
    panel->open_folder( "models" );   // 木で選んだフォルダから始める
    settle();
    frame( click_at( center( shell->doc().bounds( panel->view_button() ) ) ) );
    CHECK( panel->view() == editor::asset_view::icons );
    CHECK( panel->view_changed() );
    settle();
    CHECK_FALSE( panel->view_changed() );
    CHECK( panel->current_folder() == "models" );
    CHECK( names() == std::vector<std::string>{ "[props]", "box.glb" } );
    REQUIRE( panel->crumb( 1 ) );
    CHECK( std::string( shell->doc().text( shell->doc().first_child( panel->crumb( 0 ) ) ) ) == "assets" );
    CHECK( std::string( shell->doc().text( shell->doc().first_child( panel->crumb( 1 ) ) ) ) == "models" );
    CHECK_FALSE( panel->crumb( 2 ) );
    // パンくずの文字は小さく 1 行(文字の要素に、折り返さないスタイルのクラスを付ける。外の箱のクラスは字に届かない)
    CHECK( shell->doc().has_class( shell->doc().first_child( panel->crumb( 0 ) ), "assets-crumb-text" ) );

    wait();
    double_click( point_of( "[props]" ) );
    CHECK( panel->current_folder() == "models/props" );
    CHECK( names() == std::vector<std::string>{ "lamp.nscene" } );
    REQUIRE( panel->crumb( 2 ) );

    wait();
    frame( click_at( center( shell->doc().bounds( panel->crumb( 0 ) ) ) ) );   // assets へ
    settle();
    CHECK( panel->current_folder().empty() );
    CHECK( names() == std::vector<std::string>{ "[models]", "[textures]", "Logo.png" } );

    // セルでも選んで下のフィールド、ダブルクリックで置く頼み
    panel->open_folder( "models/props" );
    settle();
    wait();
    frame( click_at( point_of( "lamp.nscene" ) ) );
    settle();
    CHECK( std::string( shell->doc().text( panel->info() ) ).starts_with( "scene · models/props/lamp.nscene" ) );
    wait();
    const glm::vec2 lamp = point_of( "lamp.nscene" );
    platform::input_state twice = click_at( lamp );
    twice.pointer_events.push_back( { platform::mouse_button::left, true, lamp } );
    twice.pointer_events.push_back( { platform::mouse_button::left, false, lamp } );
    frame( twice );
    REQUIRE( panel->requests().size() == 1 );
    CHECK( panel->requests()[ 0 ].kind == editor::asset_request_kind::place );

    panel->set_view( editor::asset_view::tree );
    settle();
    CHECK( names().front() == "[assets]" );
}

TEST_CASE_FIXTURE( assets_fixture, "assets_panel: 選ぶと下のフィールドに種類・元ファイル・GUID、メニューと Ctrl+C でコピー、エクスプローラーで表示" )
{
    CHECK( std::string( shell->doc().text( panel->info() ) ) == "1 個" );   // 見えているアセット(ルートの Logo.png)
    panel->open_folder( "textures" );
    settle();
    REQUIRE( panel->selected() );   // フォルダを選んでいる
    CHECK( std::string( shell->doc().text( panel->info() ) ) == "textures" );
    const ui::node textures = panel->row_node( *index_of( "[textures]" ) );
    frame( click_at( center( shell->doc().bounds( shell->doc().first_child( textures ) ) ) ) );   // ▸ で開く
    settle();
    frame( click_at( point_of( "wood.png" ) ) );
    settle();
    REQUIRE( panel->selected() );
    CHECK( std::string( shell->doc().text( panel->info() ) ) == "texture · textures/wood.png · " + wood_id.to_string() );
    CHECK( panel->active() );

    platform::input_state ctrl_c = at( glm::vec2( -10.0f ) );
    ctrl_c.keys_down.set( static_cast<u8>( platform::key::control ) );
    ctrl_c.text_events.push_back( { .type = platform::text_event::kind::key, .pressed_key = platform::key::c, .control = true } );
    frame( ctrl_c );
    CHECK( clipboard.value == wood_id.to_string() );

    // 右クリック: GUID・パス・エクスプローラー
    const auto choose = [ & ]( std::string_view label ) {
        const glm::vec2 p = point_of( "wood.png" );
        platform::input_state s = at( p );
        s.pointer_events.push_back( { platform::mouse_button::right, true, p } );
        s.pointer_events.push_back( { platform::mouse_button::right, false, p } );
        frame( s );
        settle();
        REQUIRE( panel->menu().is_open() );
        const ui::node item = menu_row_labeled( panel->menu(), 0, label );
        REQUIRE( item.valid() );
        frame( click_at( menu_row_center( panel->menu(), item ) ) );
        settle();
    };
    choose( texts( "assets.copy_path" ) );
    CHECK( clipboard.value == path_to_utf8( std::filesystem::path( "/src/game/textures/wood.png" ).lexically_normal() ) );
    choose( texts( "assets.reveal" ) );
    REQUIRE( revealed.size() == 1 );
    CHECK( revealed[ 0 ] == std::filesystem::path( "/src/game" ) / "textures/wood.png" );
}

TEST_CASE_FIXTURE( assets_fixture, "assets_panel: プレハブはダブルクリックで置く頼み、ドラッグして離すと落とした所の頼み" )
{
    panel->open_folder( "models/props" );
    settle();
    const ui::node props = panel->row_node( *index_of( "[props]" ) );
    frame( click_at( center( shell->doc().bounds( shell->doc().first_child( props ) ) ) ) );
    settle();
    wait();
    const glm::vec2 lamp = point_of( "lamp.nscene" );
    platform::input_state twice = click_at( lamp );
    twice.pointer_events.push_back( { platform::mouse_button::left, true, lamp } );
    twice.pointer_events.push_back( { platform::mouse_button::left, false, lamp } );
    frame( twice );
    REQUIRE( panel->requests().size() == 1 );
    CHECK( panel->requests()[ 0 ].kind == editor::asset_request_kind::place );
    CHECK( panel->requests()[ 0 ].entry->id == lamp_id );
    settle();
    CHECK( panel->requests().empty() );

    wait();
    const glm::vec2 to( 300.0f, 200.0f );
    frame( press_at( lamp ) );
    frame( held_at( lamp + glm::vec2( 0.0f, 10.0f ) ) );
    frame( held_at( to ) );
    REQUIRE( panel->dragging() != nullptr );
    CHECK( panel->dragging()->id == lamp_id );
    frame( release_at( to ) );
    REQUIRE( panel->requests().size() == 1 );
    CHECK( panel->requests()[ 0 ].kind == editor::asset_request_kind::drop );
    CHECK( panel->requests()[ 0 ].position == to );
    CHECK( panel->dragging() == nullptr );

    // プレハブでないものもドラッグできる(インスペクタのアセットのフィールドへ。シーンに置くかはエディタが種類で決める)
    wait();
    const glm::vec2 box = point_of( "box.glb" );
    frame( press_at( box ) );
    frame( held_at( box + glm::vec2( 0.0f, 10.0f ) ) );
    frame( held_at( to ) );
    REQUIRE( panel->dragging() != nullptr );
    CHECK( panel->dragging()->type == "mesh" );
    frame( release_at( to ) );
    REQUIRE( panel->requests().size() == 1 );
    CHECK( panel->requests()[ 0 ].kind == editor::asset_request_kind::drop );
}

TEST_CASE( "assets_panel: 一覧が無ければそう出す" )
{
    ui::text_system text;
    editor::text_catalog texts;
    editor::add_editor_texts( texts );
    texts.set_language( "ja" );
    editor::editor_shell shell( text, texts, std::filesystem::path() );
    editor::assets_panel panel( { .doc = shell.doc(),
                                  .input = shell.input(),
                                  .root = shell.root(),
                                  .content = shell.panel_content( editor::panels::assets ),
                                  .texts = texts } );
    CHECK( panel.rows().size() == 1 );   // ルートだけ
    CHECK( panel.rows()[ 0 ].entry == nullptr );
}

TEST_CASE( "drop_point: 画面の点の下の地面。当たらなければカメラの前" )
{
    const glm::mat4 view = glm::lookAt( glm::vec3( 0.0f, 5.0f, 5.0f ), glm::vec3( 0.0f ), glm::vec3( 0.0f, 1.0f, 0.0f ) );
    const glm::mat4 projection = math::perspective_reversed_z( glm::radians( 60.0f ), 1.0f, 0.1f );
    const ui::world_camera down = ui::world_camera::from( view, projection, glm::vec2( 400.0f ) );
    const glm::vec3 p = editor::drop_point( down, glm::vec2( 200.0f ) );   // 真ん中: 原点の辺り
    CHECK( std::abs( p.y ) < 1e-3f );
    CHECK( glm::length( p ) < 0.05f );

    const glm::mat4 level = glm::lookAt( glm::vec3( 0.0f, 2.0f, 0.0f ), glm::vec3( 0.0f, 2.0f, -1.0f ), glm::vec3( 0.0f, 1.0f, 0.0f ) );
    const ui::world_camera ahead = ui::world_camera::from( level, projection, glm::vec2( 400.0f ) );
    const glm::vec3 q = editor::drop_point( ahead, glm::vec2( 200.0f, 10.0f ) );   // 上の方: 地面に当たらない
    CHECK( glm::length( q - glm::vec3( 0.0f, 2.0f, -5.0f ) ) < 1e-3f );
}
