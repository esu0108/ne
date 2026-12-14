// エディタの組み立て: コマンドの表(engine/src/editor/editor_commands.h)、シーンのパネルの入力の振り分け(scene_viewport.h の
// scene_input_router)、パネルの間のドラッグ(editor_frame.h。コピーしたものをどのパネルも同じに見る)

#include "editor/editor_commands.h"
#include "editor/editor_frame.h"
#include "editor/editor_shell.h"
#include "editor/editor_theme.h"
#include "editor/confirm_dialog.h"
#include "editor/assets_panel.h"
#include "editor/console_panel.h"
#include "editor/log_buffer.h"
#include "editor/hierarchy_panel.h"
#include "editor/inspector_panel.h"
#include "editor/scene_viewport.h"
#include "ne/editor/editor_texts.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"
#include "support/pointer_input.h"

#include <doctest/doctest.h>

#include <format>
#include <memory>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::test;
using editor::editor_command;
using editor::key_scope;
using editor::key_stage;

namespace
{
    platform::input_state key_down( platform::key k, editor::key_modifiers held = {} )
    {
        platform::input_state s;
        s.keys_pressed.set( static_cast<u8>( k ) );
        s.keys_down.set( static_cast<u8>( k ) );
        const auto hold = [ & ]( bool on, platform::key m ) {
            if( on )
            {
                s.keys_down.set( static_cast<u8>( m ) );
            }
        };
        hold( held.control, platform::key::control );
        hold( held.shift, platform::key::shift );
        hold( held.alt, platform::key::alt );
        return s;
    }

    struct commands_fixture
    {
        commands_fixture()
        {
            for( const editor_command c : { editor_command::copy, editor_command::paste, editor_command::paste_as_child, editor_command::save_document,
                                            editor_command::undo, editor_command::cycle_gizmo, editor_command::frame_selected, editor_command::toggle_panel } )
            {
                commands.add( c, [ this, c ]( const editor::editor_action& a ) { ran.push_back( std::format( "{}:{}", static_cast<int>( c ), a.panel ) ); } );
            }
            commands.add( editor_command::copy, [ this ]( const editor::editor_action& ) { ran.push_back( "copy" ); }, [ this ] { return can_copy; } );
            commands.bind( editor_command::copy, { platform::key::c, { .control = true } }, key_scope::scene );
            commands.bind( editor_command::paste, { platform::key::v, { .control = true } }, key_scope::scene );
            commands.bind( editor_command::paste_as_child, { platform::key::v, { .control = true, .shift = true } }, key_scope::scene );
            commands.bind( editor_command::save_document, { platform::key::s, { .control = true } }, key_scope::window );
            commands.bind( editor_command::undo, { platform::key::z, { .control = true } }, key_scope::editing );
            commands.bind( editor_command::cycle_gizmo, { platform::key::tab, {} }, key_scope::viewport );
            commands.bind( editor_command::frame_selected, { platform::key::f, {} }, key_scope::scene_or_hierarchy );
        }

        std::vector<editor_command> pressed( const platform::input_state& keys, key_stage stage = key_stage::tools )
        {
            return commands.pressed( { .viewport = keys, .window = keys, .scene_active = scene, .hierarchy_active = hierarchy, .typing = typing, .blocked = blocked },
                                     stage );
        }

        editor::editor_commands commands;
        std::vector<std::string> ran;
        bool can_copy = true;
        bool scene = true;
        bool hierarchy = false;
        bool typing = false;
        bool blocked = false;
    };
}

TEST_CASE_FIXTURE( commands_fixture, "editor_commands: メニューの頼みを動かし、押せないものは動かさない。足し直すと置き換える" )
{
    CHECK( commands.run( editor::editor_action{ .command = editor_command::toggle_panel, .panel = "console" } ) );
    CHECK( ran == std::vector<std::string>{ std::format( "{}:console", static_cast<int>( editor_command::toggle_panel ) ) } );
    ran.clear();
    CHECK( commands.run( editor::editor_action{ .command = editor_command::copy } ) );
    CHECK( ran == std::vector<std::string>{ "copy" } );   // 後から足したもの
    can_copy = false;
    CHECK_FALSE( commands.enabled( editor_command::copy ) );
    CHECK_FALSE( commands.run( editor::editor_action{ .command = editor_command::copy } ) );
    CHECK_FALSE( commands.run( editor::editor_action{ .command = editor_command::stop } ) );   // 無いコマンド
    CHECK( ran.size() == 1 );
}

TEST_CASE_FIXTURE( commands_fixture, "editor_commands: キーは修飾キーがちょうど同じときだけ、効く所と段を見る" )
{
    using platform::key;
    CHECK( pressed( key_down( key::v, { .control = true } ) ) == std::vector{ editor_command::paste } );
    CHECK( pressed( key_down( key::v, { .control = true, .shift = true } ) ) == std::vector{ editor_command::paste_as_child } );
    CHECK( pressed( key_down( key::c ) ).empty() );                               // Ctrl が無い
    CHECK( pressed( key_down( key::c, { .control = true, .alt = true } ) ).empty() );   // Alt が余る
    CHECK( pressed( key_down( key::tab ) ) == std::vector{ editor_command::cycle_gizmo } );

    // scene: ヒエラルキーを最後に押していれば効かない。scene_or_hierarchy はどちらでも
    hierarchy = true;
    CHECK( pressed( key_down( key::c, { .control = true } ) ).empty() );
    CHECK( pressed( key_down( key::f ) ) == std::vector{ editor_command::frame_selected } );
    scene = false;
    hierarchy = false;
    CHECK( pressed( key_down( key::f ) ).empty() );

    // window は入力フィールドに打っている間も効き、ゲーム・確認の間は効かない。editing は history の段で、打っている間は効かない
    typing = true;
    CHECK( pressed( key_down( key::s, { .control = true } ) ) == std::vector{ editor_command::save_document } );
    CHECK( pressed( key_down( key::z, { .control = true } ), key_stage::history ).empty() );
    typing = false;
    CHECK( pressed( key_down( key::z, { .control = true } ) ).empty() );   // tools の段では見ない
    CHECK( pressed( key_down( key::z, { .control = true } ), key_stage::history ) == std::vector{ editor_command::undo } );
    blocked = true;
    CHECK( pressed( key_down( key::s, { .control = true } ) ).empty() );
    CHECK( pressed( key_down( key::z, { .control = true } ), key_stage::history ).empty() );

    // handle_keys は押せないものを動かさない
    blocked = false;
    scene = true;
    can_copy = false;
    commands.handle_keys( { .viewport = key_down( key::c, { .control = true } ), .window = {}, .scene_active = true }, key_stage::tools );
    CHECK( ran.empty() );
}

TEST_CASE( "scene_input_router: パネルの上で押したら離すまで受け取り、UI が使うポインタ・キーは渡さず、位置はパネルの中" )
{
    editor::scene_input_router router;
    const glm::vec2 origin( 100.0f, 50.0f );

    platform::input_state input = router.route( press_at( glm::vec2( 150.0f, 80.0f ) ), origin, true, false );
    CHECK( router.pointer() );
    CHECK( router.active() );
    CHECK( router.captured() );
    CHECK( input.cursor == glm::vec2( 50.0f, 30.0f ) );
    REQUIRE( input.pointer_events.size() == 1 );
    CHECK( input.pointer_events[ 0 ].position == glm::vec2( 50.0f, 30.0f ) );

    // 押したままパネルの外(ほかの UI の上)へ出ても受け取り続ける
    input = router.route( held_at( glm::vec2( 20.0f, 20.0f ) ), origin, false, false );
    CHECK( router.pointer() );
    CHECK( input.buttons_down.any() );
    input = router.route( release_at( glm::vec2( 20.0f, 20.0f ) ), origin, false, false );
    CHECK_FALSE( router.captured() );
    CHECK_FALSE( router.pointer() );
    CHECK( input.pointer_events.empty() );   // 離したのはパネルの外

    // 外で押すと、最後に押したのはシーンでない。キーは UI が使っていれば消す
    platform::input_state keys = press_at( glm::vec2( 20.0f, 20.0f ) );
    keys.keys_pressed.set( static_cast<u8>( platform::key::f ) );
    input = router.route( keys, origin, false, true );
    CHECK_FALSE( router.active() );
    CHECK_FALSE( router.pointer() );
    CHECK_FALSE( input.pressed( platform::key::f ) );
    CHECK( input.cursor == glm::vec2( -80.0f, -30.0f ) );   // カーソルの位置は残す
}

namespace
{
    struct linked
    {
        entt::entity target = entt::null;
    };

    // ヒエラルキーとインスペクタを同じ外枠に置き、editor_app と同じ順(ヒエラルキー → インスペクタ)で呼ぶ
    struct panels_fixture
    {
        panels_fixture()
        {
            editor::add_editor_texts( texts );
            texts.set_language( "ja" );
            scene::register_components( components );
            components.component<linked>( "linked" ).field<&linked::target>( "target" );
            shell = std::make_unique<editor::editor_shell>( text, texts, std::filesystem::path() );
            hierarchy = std::make_unique<editor::hierarchy_panel>( editor::hierarchy_context{ .doc = shell->doc(),
                                                                                             .input = shell->input(),
                                                                                             .root = shell->root(),
                                                                                             .content = shell->panel_content( editor::panels::hierarchy ),
                                                                                             .texts = texts,
                                                                                             .registry = registry,
                                                                                             .components = components } );
            inspector = std::make_unique<editor::inspector_panel>( editor::inspector_panel_context{ .doc = shell->doc(),
                                                                                                   .input = shell->input(),
                                                                                                   .root = shell->root(),
                                                                                                   .content = shell->panel_content( editor::panels::inspector ),
                                                                                                   .texts = texts,
                                                                                                   .registry = registry,
                                                                                                   .components = components } );
        }
        ~panels_fixture()
        {
            inspector.reset();
            hierarchy.reset();
            shell.reset();
        }

        void frame( const platform::input_state& input = at( glm::vec2( -10.0f ) ) )
        {
            shell->begin_frame( input, 0.016f );
            const editor::editor_frame f{ .raw = input,
                                          .input = shell->layer_input(),
                                          .delta_time = 0.016f,
                                          .selected = selected,
                                          .drag = { .entity = hierarchy->dragging() } };   // 呼ぶ前にコピーする
            hierarchy->process( f );
            inspector->process( f );
            shell->end_frame( glm::vec2( 1400.0f, 900.0f ), 1.0f, {} );
        }

        glm::vec2 center_of( ui::node n ) const
        {
            const ui::rect r = shell->doc().bounds( n );
            return ( r.min + r.max ) * 0.5f;
        }

        ui::text_system text;
        editor::text_catalog texts;
        scene::component_registry components;
        entt::registry registry;
        editor::selection selected;
        std::unique_ptr<editor::editor_shell> shell;
        std::unique_ptr<editor::hierarchy_panel> hierarchy;
        std::unique_ptr<editor::inspector_panel> inspector;
    };
}

TEST_CASE_FIXTURE( panels_fixture, "editor_frame: ヒエラルキーが離したフレームに自分のドラッグを終えても、コピーしたものでインスペクタのフィールドに入る" )
{
    const entt::entity a = registry.create();
    registry.emplace<scene::entity_name>( a, "A" );
    registry.emplace<linked>( a );
    const entt::entity b = registry.create();
    registry.emplace<scene::entity_name>( b, "B" );
    selected.select( a );
    frame();
    frame();

    const auto row = hierarchy->row_of( b );
    REQUIRE( row );
    const glm::vec2 from = center_of( hierarchy->list().node_of( *row ) ) + glm::vec2( 30.0f, 0.0f );
    const ui::node field = inspector->editor_of( "target" );
    REQUIRE( field );
    const glm::vec2 to = center_of( field );
    frame( press_at( from ) );
    frame( held_at( from + glm::vec2( 0.0f, 12.0f ) ) );
    frame( held_at( to ) );
    CHECK( ( hierarchy->dragging() == b ) );
    CHECK( inspector->drop_target( "target" ) );
    frame( release_at( to ) );
    CHECK( ( hierarchy->dragging() == entt::null ) );
    CHECK( ( registry.get<linked>( a ).target == b ) );
    CHECK( ( scene::parent_of( registry, b ) == entt::null ) );   // ヒエラルキーでは何もしない(パネルの外で離した)
}

TEST_CASE( "editor_theme: 色の変数を前に付けても警告の行の番号は元のまま。どのパネルのスタイルシートにも知らない変数・項目が無い" )
{
    ui::style_sheet sheet;
    const ui::style_parse_result parsed = ui::parse_style_sheet( editor::themed( "\n.a { color: $accent; }\n.b { colr: $text; }\n" ), sheet, "test.nss" );
    CHECK( parsed.rules == 2 );
    REQUIRE( parsed.messages.size() == 1 );
    CHECK( parsed.messages[ 0 ].find( "test.nss:3" ) != std::string::npos );

    editor::log_buffer seen;   // 作る間のログを受け取る
    {
        ui::text_system text;
        editor::text_catalog texts;
        editor::add_editor_texts( texts );
        scene::component_registry components;
        scene::register_components( components );
        entt::registry registry;
        editor::log_buffer log( 10, false );
        editor::editor_shell shell( text, texts, std::filesystem::path() );
        editor::confirm_dialog dialog( text, shell.root() );
        editor::console_panel console( { .doc = shell.doc(), .input = shell.input(), .content = shell.panel_content( editor::panels::console ), .texts = texts, .log = log } );
        editor::assets_panel assets( { .doc = shell.doc(), .input = shell.input(), .root = shell.root(), .content = shell.panel_content( editor::panels::assets ), .texts = texts } );
        editor::hierarchy_panel hierarchy( { .doc = shell.doc(),
                                             .input = shell.input(),
                                             .root = shell.root(),
                                             .content = shell.panel_content( editor::panels::hierarchy ),
                                             .texts = texts,
                                             .registry = registry,
                                             .components = components } );
        editor::inspector_panel inspector( { .doc = shell.doc(),
                                             .input = shell.input(),
                                             .root = shell.root(),
                                             .content = shell.panel_content( editor::panels::inspector ),
                                             .texts = texts,
                                             .registry = registry,
                                             .components = components } );
    }
    seen.update();
    for( const editor::log_entry& e : seen.entries() )
    {
        CHECK_MESSAGE( e.text.find( "スタイルシート" ) == std::string::npos, e.text );
    }
}
