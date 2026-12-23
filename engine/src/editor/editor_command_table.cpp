#include "editor_command_table.h"

#include "ne/core/log.h"
#include "ne/core/utf8.h"
#include "ne/platform/window.h"

#include "editor_workspaces.h"

#include <string>
#include <string_view>

namespace ne::editor
{
    namespace
    {
        using platform::key;
        constexpr key_modifiers none{};
        constexpr key_modifiers control{ .control = true };
        constexpr key_modifiers control_shift{ .control = true, .shift = true };

        // 引数を使わないコマンド
        void add_simple( editor_commands& commands, editor_command command, std::function<void()> run, editor_commands::predicate enabled = {} )
        {
            commands.add( command, [ run = std::move( run ) ]( const editor_action& ) { run(); }, std::move( enabled ) );
        }

        // シーンの NavMesh を焼く(結果はログ。焼いたら見せる)
        void bake_navigation( nav_tool& tool, const std::filesystem::path& scene_file )
        {
            auto baked = tool.bake( scene_file );
            if( !baked )
            {
                log_error( "NavMesh を焼けません: {}", baked.error().message );
                return;
            }
            for( const std::string& warning : baked->warnings )
            {
                log_warning( "{}", warning );
            }
            const nav::build_stats& stats = baked->stats;
            log_info( "NavMesh を焼きました: {}(タイル {} 枚、多角形 {} 個、{:.0f} ms)", path_to_utf8( baked->file.filename() ), stats.tiles, stats.polygons,
                      stats.milliseconds );
            tool.set_shown( true );
        }
    }

    void add_window_commands( editor_commands& commands, platform::window& window )
    {
        using enum editor_command;
        add_simple( commands, quit, [ &window ] { window.request_close(); } );
    }

    void add_file_commands( editor_commands& commands, document_manager& documents, std::function<edit_history&()> history )
    {
        using enum editor_command;
        // ファイルと元に戻すは選んでいる対象に(シーンはプレイしている間はできない)。結果はログとステータスバーに出る
        // 保存・元に戻すの対象は今のワークスペースで選んでいる対象(無ければ使えない)
        add_simple(
            commands, save_document,
            [ &documents ] {
                if( editor_document* target = documents.active() )
                {
                    (void)documents.save( *target );
                }
            },
            [ &documents ] { return documents.active() != nullptr && documents.active()->can_save(); } );
        add_simple( commands, save_all_documents, [ &documents ] { (void)documents.save_all(); }, [ &documents ] { return documents.can_save_all(); } );
        add_simple(
            commands, revert_document,
            [ &documents ] {
                if( editor_document* target = documents.active() )
                {
                    target->revert();
                }
            },
            [ &documents ] { return documents.active() != nullptr && documents.active()->can_revert(); } );
        add_simple( commands, undo, [ history ] { history().undo(); }, [ history ] { return history().can_undo(); } );
        add_simple( commands, redo, [ history ] { history().redo(); }, [ history ] { return history().can_redo(); } );
        commands.bind( save_document, { key::s, control }, key_scope::window );   // 入力フィールドに打っている間も
        commands.bind( save_all_documents, { key::s, control_shift }, key_scope::window );
        commands.bind( undo, { key::z, control }, key_scope::editing );
        commands.bind( redo, { key::y, control }, key_scope::editing );
        commands.bind( redo, { key::z, control_shift }, key_scope::editing );
    }

    void add_layout_commands( editor_commands& commands, editor_shell& shell, editor_documents& documents )
    {
        using enum editor_command;
        commands.add( reset_layout, [ &shell, &documents ]( const editor_action& a ) {
            if( !a.workspace.empty() )
            {
                documents.switch_to( a.workspace );   // 結果が見えるように、そのワークスペースで
            }
            shell.reset_layout();
        } );
        commands.add( switch_workspace, [ &documents ]( const editor_action& a ) { documents.switch_to( a.workspace ); } );
        commands.add( toggle_panel, [ &shell, &documents ]( const editor_action& a ) {
            if( !a.workspace.empty() )
            {
                documents.switch_to( a.workspace );
            }
            shell.toggle_panel( a.panel );
        } );
        const auto to = []( std::string_view name ) { return editor_action{ .command = switch_workspace, .workspace = std::string( name ) }; };
        commands.bind( to( workspaces::scene ), { key::digit_1, control }, key_scope::window );
        commands.bind( to( workspaces::pipeline ), { key::digit_2, control }, key_scope::window );
        commands.bind( to( workspaces::ui ), { key::digit_3, control }, key_scope::window );
        commands.bind( to( workspaces::localization ), { key::digit_4, control }, key_scope::window );
        commands.bind( to( workspaces::audio ), { key::digit_5, control }, key_scope::window );
        commands.bind( to( workspaces::model ), { key::digit_6, control }, key_scope::window );
        commands.bind( to( workspaces::material ), { key::digit_7, control }, key_scope::window );
        commands.bind( to( workspaces::input ), { key::digit_8, control }, key_scope::window );
        commands.bind( to( workspaces::runtime ), { key::digit_9, control }, key_scope::window );
    }

    void add_gizmo_commands( editor_commands& commands, gizmo& tools )
    {
        using enum editor_command;
        add_simple( commands, gizmo_translate, [ &tools ] { tools.set_mode( gizmo_mode::translate ); } );
        add_simple( commands, gizmo_rotate, [ &tools ] { tools.set_mode( gizmo_mode::rotate ); } );
        add_simple( commands, gizmo_scale, [ &tools ] { tools.set_mode( gizmo_mode::scale ); } );
        add_simple( commands, cycle_gizmo, [ &tools ] { tools.set_mode( static_cast<gizmo_mode>( ( static_cast<int>( tools.mode() ) + 1 ) % 3 ) ); } );
        add_simple( commands, toggle_space, [ &tools ] { tools.set_space( tools.space() == gizmo_space::world ? gizmo_space::local : gizmo_space::world ); } );
        commands.bind( cycle_gizmo, { key::tab, none }, key_scope::viewport );
        commands.bind( toggle_space, { key::x, none }, key_scope::viewport );   // Ctrl+X は切り取り
    }

    void add_play_commands( editor_commands& commands, play_controller& controller )
    {
        using enum editor_command;
        const play_session& session = controller.session();
        add_simple( commands, play, [ &controller ] { controller.toggle(); }, [ &session ] { return session.can_play(); } );   // プレイしている間は一時停止・再開
        add_simple( commands, pause, [ &controller ] { controller.toggle_pause(); }, [ &session ] { return session.playing(); } );
        add_simple( commands, stop, [ &controller ] { controller.stop(); }, [ &session ] { return session.playing(); } );
    }

    void add_selection_commands( editor_commands& commands, hierarchy_panel& hierarchy, selection& selected, scene_viewport& viewport )
    {
        using enum editor_command;
        const auto has_selection = [ &selected ] { return !selected.empty(); };
        add_simple( commands, cut, [ &hierarchy, &selected ] { (void)hierarchy.cut( selected ); }, has_selection );
        add_simple( commands, copy, [ &hierarchy, &selected ] { (void)hierarchy.copy( selected ); }, has_selection );
        add_simple( commands, paste, [ &hierarchy, &selected ] { (void)hierarchy.paste( selected, false ); } );
        add_simple( commands, paste_as_child, [ &hierarchy, &selected ] { (void)hierarchy.paste( selected, true ); }, has_selection );
        add_simple( commands, duplicate, [ &hierarchy, &selected ] { (void)hierarchy.duplicate( selected ); }, has_selection );
        add_simple( commands, delete_selection, [ &hierarchy, &selected ] { hierarchy.destroy_selection( selected ); }, has_selection );
        add_simple( commands, frame_selected, [ &viewport, &selected ] { viewport.frame_selected( selected ); }, has_selection );
        commands.bind( duplicate, { key::d, control }, key_scope::scene );   // ヒエラルキーを最後に押していれば、そちらが受ける
        commands.bind( copy, { key::c, control }, key_scope::scene );
        commands.bind( cut, { key::x, control }, key_scope::scene );
        commands.bind( paste, { key::v, control }, key_scope::scene );
        commands.bind( paste_as_child, { key::v, control_shift }, key_scope::scene );
        commands.bind( delete_selection, { key::delete_key, none }, key_scope::scene );
        commands.bind( frame_selected, { key::f, none }, key_scope::scene_or_hierarchy );
    }

    void add_navigation_commands( editor_commands& commands, nav_tool& navigation, const scene_tab& scene_doc, const play_session& session )
    {
        using enum editor_command;
        const auto available = [ &navigation ] { return navigation.available(); };
        add_simple( commands, bake_nav_mesh, [ &navigation, &scene_doc ] { bake_navigation( navigation, scene_doc.file() ); }, [ &navigation, &session ] { return navigation.available() && !session.playing(); } );
        add_simple( commands, toggle_nav_mesh, [ &navigation ] { navigation.set_shown( !navigation.shown() ); }, available );
        add_simple( commands, toggle_nav_path, [ &navigation ] { navigation.set_testing_path( !navigation.testing_path() ); }, available );
        add_simple( commands, toggle_nav_agents, [ &navigation ] { navigation.set_agents_shown( !navigation.agents_shown() ); }, available );
    }

    void add_lighting_commands( editor_commands& commands, lightmap_tool& lightmap, environment_capture_tool& captures, const scene_tab& scene_doc,
                                const play_session& session )
    {
        using enum editor_command;
        add_simple(
            commands, bake_lightmaps,
            [ &lightmap, &scene_doc ] {
                auto started = lightmap.start( scene_doc.file() );
                if( !started )
                {
                    log_error( "ライトマップをベイクできません: {}", started.error().message );
                    return;
                }
                log_info( "ライトマップをベイクします: {} 個の物、ページ {} 枚({}×{})、照度のボリューム {} 個(プローブ {} 個)", started->targets, started->pages,
                          started->resolution, started->resolution, started->volumes, started->probes );
            },
            [ &lightmap, &session ] { return lightmap.available() && !lightmap.baking() && !session.playing(); } );
        add_simple( commands, cancel_lightmaps, [ &lightmap ] { lightmap.cancel(); }, [ &lightmap ] { return lightmap.baking(); } );
        add_simple(
            commands, capture_environments,
            [ &captures, &scene_doc ] {
                auto started = captures.start( scene_doc.file() );
                if( !started )
                {
                    log_error( "環境マップを作れません: {}", started.error().message );
                    return;
                }
                log_info( "環境マップを作ります: {} か所", started.value() );
            },
            [ &captures, &session ] { return captures.available() && !captures.capturing() && !session.playing(); } );
    }

    void add_log_commands( editor_commands& commands, editor_shell& shell, console_panel& console )
    {
        using enum editor_command;
        commands.add( show_log, [ &shell, &console ]( const editor_action& a ) {
            shell.show_panel( panels::console );
            console.show_only( a.log.value_or( log_level::warning ) );
        } );
    }
}
