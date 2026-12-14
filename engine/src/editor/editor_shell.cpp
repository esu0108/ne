#include "editor_shell.h"

#include "editor_theme.h"
#include "panel_helpers.h"

#include "ne/core/file.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/font_library.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <span>

namespace ne::editor
{
    namespace
    {
        constexpr float title_bar_height = 36.0f;   // 論理ピクセル

        constexpr std::string_view bar_style = R"nss(
.title-bar { background: $bar; color: $text-body; }
.title-bar.inactive { color: #e8e8ee80; }   /* ウィンドウが後ろのとき(レイヤーが詳しさより先に効くので、ウィジェットの .title-bar.inactive の代わり) */
.title-bar-text { display: none; }
.tool-group { gap: 2px; padding: 3px; border-radius: 7px; background: $hover-soft; }
.tool { padding: 0 8px; border-radius: 5px; cursor: pointer; color: $text-body; transition: background 0.1s; }
.tool:hover { background: $hover; }
.tool:pressed { background: $hover-soft; }
.tool.active { background: #4c8dff4d; color: #ffffff; }
.tool:disabled { opacity: 0.35; cursor: not-allowed; }
.tool-label { font-size: 12px; white-space: nowrap; }
.tool-hidden { display: none; }
)nss";

        constexpr std::string_view shell_style = R"nss(
.status-bar { gap: 20px; padding: 0 12px; background: $bar; color: $text-muted; }
.status-text { font-size: 12px; white-space: nowrap; }
.dock-panel.viewport { background: #0b0c0f; }
.dock-panel.viewport.game-input { border: 1px $accent; }
.status-count { gap: 4px; padding: 0 6px; border-radius: 4px; cursor: pointer; }
.status-count:hover { background: $hover; }
.status-count.warning { color: $warning; }
.status-count.error { color: $error; }
.status-progress { gap: 8px; }
.status-progress-track { border-radius: 3px; background: $field; }
.status-progress-fill { border-radius: 3px; background: $accent; }
.status-hidden { display: none; }
.ws-bar { height: 32px; padding: 0 10px; gap: 4px; background: $bar; border-bottom: 1px $border; }
.ws-tab { height: 24px; padding: 0 12px; gap: 7px; border-radius: 6px; color: $text-muted; cursor: pointer; transition: background 0.1s, color 0.1s; }
.ws-tab:hover { background: $hover; color: $text-body; }
.ws-tab.active { background: $accent-33; color: $text; }
.ws-tab-text { font-size: 12px; white-space: nowrap; }
.scene-hint { font-size: 12px; color: $text; padding: 3px 8px; border-radius: 4px; background: #00000099; white-space: nowrap; }
)nss";

    }

    editor_shell::editor_shell( ui::text_system& text, const text_catalog& texts, std::filesystem::path layout_file )
        : m_texts( texts ),
          m_layout_file( std::move( layout_file ) ),
          m_root( text ),
          m_bar( text, { .height = title_bar_height } ),
          m_doc( text ),
          m_input( m_doc, { .keyboard_navigation = false, .gamepad_navigation = false } ),
          m_shell_layer( m_root.add_layer( m_doc, m_input,
                                           { .order = 0, .hit = [ this ]( glm::vec2 p ) { return shell_hit( p ); }, .default_focus = true } ) ),
          m_bar_layer( m_root.add_layer( m_bar.doc(), m_bar.input(), { .order = 10, .takes_focus = false } ) ),
          m_menu( m_root, m_bar_layer, m_bar.content() ),
          m_body( [ this ] {
              // 外枠: タイトルバーの分の空き → ドッキング → ステータスバー
              ui::layout_style& frame = m_doc.edit_layout( m_doc.root() );
              frame.direction = ui::flex_direction::column;
              ui::layout_style top;
              top.height = ui::length::px( title_bar_height );
              top.flex_shrink = 0.0f;
              m_doc.create( m_doc.root(), top );
              ui::layout_style body;
              body.direction = ui::flex_direction::column;
              body.flex_grow = 1.0f;
              body.flex_basis = ui::length::px( 0.0f );
              body.min_height = ui::length::px( 0.0f );
              return m_doc.create( m_doc.root(), body );
          }() ),
          m_dock( m_doc, m_input, m_body )
    {
#if defined( NE_DEBUG )
        // C++ のスタイルとクラスの規則が同じ項目を決めていたらログに出す(規則の値は黙って効かない)
        m_doc.set_report_style_conflicts( true );
        m_bar.doc().set_report_style_conflicts( true );
        m_root.popup_document().set_report_style_conflicts( true );
#endif
        ui::parse_style_sheet( themed( bar_style ), m_bar.style(), "editor_title_bar.nss" );
        m_bar.style_changed();
        m_sheet = shared_style_sheet( m_doc, "editor_shell.nss", shell_style );
        build_title_bar();
        build_workspace_bar();
        build_panels();
        load_layouts();
        build_status_bar();
        refresh_menu();
    }

    editor_shell::~editor_shell()
    {
        if( m_layout_dirty )   // ドラッグの途中で閉じた
        {
            save_layout();
        }
    }

    void editor_shell::set_fonts( const ui::font_library& fonts )
    {
        m_doc.set_fonts( fonts );
        m_bar.set_fonts( fonts );
        m_root.set_fonts( fonts );
    }

    // --- 作る ---

    void editor_shell::build_title_bar()
    {
        ui::document& bar_ui = m_bar.doc();
        const auto add_tool = [ & ]( ui::node group, editor_command command, std::string_view icon, std::string_view label = {} ) {
            ui::layout_style box = row_layout();
            box.height = ui::length::px( 26.0f );
            box.gap = glm::vec2( 6.0f );
            const ui::node n = bar_ui.create( group, "tool", box );
            if( !icon.empty() )
            {
                ui::layout_style icon_layout;
                icon_layout.width = ui::length::px( 16.0f );
                icon_layout.height = ui::length::px( 16.0f );
                bar_ui.create_icon( n, icon, icon_layout );
            }
            if( !label.empty() )
            {
                bar_ui.set_classes( bar_ui.create_text( n, label ), "tool-label" );
            }
            m_tools.push_back( { .command = command, .box = n } );
            return n;
        };

        // 真ん中に再生(プレイしている間は一時停止のアイコン)と停止(押せるかとアイコンは set_play_state())
        ui::layout_style play_layout = row_layout();
        play_layout.margin_auto = ui::edge_flags::horizontal();
        const ui::node play = bar_ui.create( m_bar.content(), "tool-group", play_layout );
        const ui::node play_button = add_tool( play, editor_command::play, "play" );
        m_play_icon = bar_ui.first_child( play_button );
        ui::layout_style icon_layout;
        icon_layout.width = ui::length::px( 16.0f );
        icon_layout.height = ui::length::px( 16.0f );
        m_pause_icon = bar_ui.create_icon( play_button, "pause", icon_layout );
        bar_ui.add_class( m_pause_icon, "tool-hidden" );
        bar_ui.set_state( play_button, ui::state_bit::disabled, true );
        bar_ui.set_state( add_tool( play, editor_command::stop, "stop" ), ui::state_bit::disabled, true );

        // 右にギズモの向きと座標系
        ui::layout_style gizmo_layout = row_layout();
        gizmo_layout.margin.right = 8.0f;
        const ui::node gizmo = bar_ui.create( m_bar.content(), "tool-group", gizmo_layout );
        add_tool( gizmo, editor_command::gizmo_translate, "move" );
        add_tool( gizmo, editor_command::gizmo_rotate, "rotate" );
        add_tool( gizmo, editor_command::gizmo_scale, "scale" );
        const ui::node space = add_tool( gizmo, editor_command::toggle_space, {}, m_texts( "toolbar.world" ) );
        m_space_label = bar_ui.first_child( space );
    }

    void editor_shell::build_workspace_bar()
    {
        m_workspace_bar = m_doc.create( m_doc.root(), "ws-bar", row_layout() );
        m_doc.move( m_workspace_bar, m_doc.root(), m_body );   // タイトルバーの下、ドッキングの上
        for( const workspace_info& w : workspace_table() )
        {
            const ui::node tab = m_doc.create( m_workspace_bar, "ws-tab", row_layout() );
            m_doc.create_icon( tab, w.icon, fixed_size( 14.0f ) );
            const ui::node title = m_doc.create_text( tab, m_texts( w.title ) );
            m_doc.set_classes( title, "ws-tab-text" );
            m_workspaces.push_back( { .info = &w, .layout = w.default_layout(), .saved = {}, .tab = tab, .title = title } );
        }
        m_doc.add_class( m_workspaces.front().tab, "active" );
    }

    void editor_shell::build_panels()
    {
        for( const panel_info& p : panel_table() )
        {
            const ui::node content = m_dock.add_panel( p.id, m_texts( p.title ) );
            m_contents.emplace_back( p.id, content );
            if( p.id == panels::scene || p.id == panels::game )
            {
                m_doc.add_class( content, "viewport" );   // 3D の画面の画像(set_scene_image() / set_game_image())
                ui::layout_style fill;
                fill.position = ui::position::absolute;
                fill.width = ui::length::percent( 100.0f );
                fill.height = ui::length::percent( 100.0f );
                ( p.id == panels::scene ? m_scene_image : m_game_image ).node = m_doc.create_image( content, {}, fill );
                m_doc.edit_layout( content ).position = ui::position::relative;
                if( p.id == panels::game )
                {
                    m_game_content = content;
                }
                else
                {
                    // 左下に少しの間だけ出す文字(カメラの速さ)
                    ui::layout_style hint;
                    hint.position = ui::position::absolute;
                    hint.inset.left = 8.0f;
                    hint.inset.bottom = 8.0f;
                    hint.inset_specified.bottom = true;   // 下からの距離
                    m_scene_hint = m_doc.create_text( content, "", {}, hint );
                    m_doc.set_classes( m_scene_hint, "scene-hint status-hidden" );
                }
            }
        }
    }

    // 配置のファイル(editor_workspaces.h)。無いワークスペースは既定の配置
    void editor_shell::load_layouts()
    {
        const std::string text = m_layout_file.empty() ? std::string() : read_text_file( m_layout_file ).value_or( std::string() );
        workspace_layouts_read read = read_workspace_layouts( text );
        for( const std::string& error : read.errors )
        {
            log_warning( "エディタの配置を読めません: {}({})。既定の配置にします", error, path_to_utf8( m_layout_file ) );
        }
        for( workspace_layout& l : read.layouts )
        {
            const auto it = std::ranges::find( m_workspaces, l.workspace, []( const workspace_entry& w ) { return w.info->id; } );
            if( it != m_workspaces.end() )
            {
                it->layout = std::move( l.layout );
            }
        }
        for( workspace_entry& w : m_workspaces )
        {
            w.saved = w.layout;
        }
        m_dock.set_layout( m_workspaces[ m_workspace ].layout );
    }

    void editor_shell::build_status_bar() { m_status.emplace( m_doc, m_doc.root(), m_texts ); }

    void editor_shell::refresh_menu()
    {
        editor_menu_state state{ .file = m_document_commands, .navigation = m_navigation_commands, .lighting = m_lighting_commands, .has_selection = m_has_selection, .undo = m_undo_label, .redo = m_redo_label };
        for( std::size_t w = 0; w < m_workspaces.size(); ++w )
        {
            editor_menu_state::workspace& entry = state.workspaces.emplace_back( editor_menu_state::workspace{ .info = m_workspaces[ w ].info } );
            // 今のワークスペースはドッキングの配置、ほかは覚えている配置でマークを付ける
            for( const std::string_view panel : entry.info->panels )
            {
                entry.shown.push_back( w == m_workspace ? m_dock.shown( panel ) : m_workspaces[ w ].layout.contains( panel ) );
            }
        }
        m_menu.set_items( build_editor_menu( state, m_texts, m_menu_actions ) );
    }

    // --- 1 フレーム ---

    bool editor_shell::shell_hit( glm::vec2 point ) const
    {
        const ui::node n = m_doc.hit_test( point );
        if( !n || n == m_doc.root() )
        {
            return false;
        }
        // シーンとゲームの中身の上は UI ではない(3D の画面へ)
        for( const std::string_view id : { panels::scene, panels::game } )
        {
            if( m_dock.visible( id ) && m_dock.content_bounds( id ).contains( point ) )
            {
                return false;
            }
        }
        return true;
    }

    void editor_shell::begin_frame( const platform::input_state& raw, float delta_time )
    {
        m_commands.clear();
        m_root.begin_frame( raw, {}, delta_time );
        m_bar.begin_frame( m_root.input( m_bar_layer ), delta_time );
        const platform::input_state& shell_input = m_root.input( m_shell_layer );
        m_input.process( shell_input, {}, delta_time );
        m_menu.process();
        m_dock.process();
        // 境界線・タブのドラッグ中は配置が毎フレーム変わるので、離してから 1 度だけ残す
        m_layout_dirty = m_layout_dirty || m_dock.changed();
        if( m_layout_dirty && !m_input.dragging( m_dock.root() ) )
        {
            m_layout_dirty = false;
            save_layout();
            refresh_menu();
        }
        read_menu();
        read_tools();
        for( const workspace_entry& w : m_workspaces )
        {
            if( m_input.clicked( w.tab ) )
            {
                m_commands.push_back( { .command = editor_command::switch_workspace, .workspace = std::string( w.info->id ) } );
            }
        }
        if( m_input.clicked( m_status->warnings() ) )
        {
            m_commands.push_back( { .command = editor_command::show_log, .log = log_level::warning } );
        }
        if( m_input.clicked( m_status->errors() ) )
        {
            m_commands.push_back( { .command = editor_command::show_log, .log = log_level::error } );
        }
        m_scene_pointer = m_root.pointer_free() && raw.cursor_inside && m_dock.visible( panels::scene ) &&
                          m_dock.content_bounds( panels::scene ).contains( raw.cursor );
    }

    void editor_shell::read_menu()
    {
        if( const std::optional<u32> id = m_menu.selected(); id && *id >= 1 && *id <= m_menu_actions.size() )
        {
            m_commands.push_back( m_menu_actions[ *id - 1 ] );
        }
    }

    void editor_shell::read_tools()
    {
        for( const tool& t : m_tools )
        {
            if( m_bar.input().clicked( t.box ) && !( m_bar.doc().state( t.box ) & ui::state_bit::disabled ) )
            {
                m_commands.push_back( { .command = t.command } );
            }
        }
    }

    std::optional<ui::rect> editor_shell::inspector_area() const noexcept
    {
        const ui::rect r = m_dock.content_bounds( panels::inspector );
        if( r.empty() )
        {
            return std::nullopt;
        }
        return ui::rect{ r.min / m_scale, r.max / m_scale };
    }

    ui::node editor_shell::panel_content( std::string_view id ) const noexcept
    {
        const auto it = std::ranges::find( m_contents, id, &std::pair<std::string_view, ui::node>::first );
        return it != m_contents.end() ? it->second : ui::node{};
    }

    std::optional<ui::rect> editor_shell::scene_area() const noexcept
    {
        const ui::rect r = m_dock.content_bounds( panels::scene );
        return r.empty() ? std::nullopt : std::optional<ui::rect>( r );
    }

    void editor_shell::set_scene_image( u32 texture, glm::vec2 size )
    {
        show_image( m_scene_image, texture, size );
    }

    std::optional<ui::rect> editor_shell::game_area() const noexcept
    {
        const ui::rect r = m_dock.content_bounds( panels::game );
        return r.empty() ? std::nullopt : std::optional<ui::rect>( r );
    }

    void editor_shell::set_game_image( u32 texture, glm::vec2 size )
    {
        show_image( m_game_image, texture, size );
    }

    void editor_shell::show_image( panel_image& panel_icon, u32 texture, glm::vec2 size )
    {
        if( texture == panel_icon.texture && size == panel_icon.size )
        {
            return;
        }
        panel_icon.texture = texture;
        panel_icon.size = size;
        ui::image_content content;
        content.texture = texture;
        content.size = size;
        m_doc.set_image( panel_icon.node, content );
    }

    void editor_shell::set_play_state( bool can_play, bool playing, bool paused )
    {
        ui::document& bar_ui = m_bar.doc();
        for( const tool& t : m_tools )
        {
            bool enabled = true;
            bool active = false;
            switch( t.command )
            {
            case editor_command::play: enabled = can_play; active = playing && !paused; break;   // プレイしている間に押すと一時停止・再開
            case editor_command::stop: enabled = playing; break;
            default: continue;
            }
            bar_ui.set_state( t.box, ui::state_bit::disabled, !enabled );
            if( bar_ui.has_class( t.box, "active" ) != active )
            {
                bar_ui.toggle_class( t.box, "active", active );
            }
        }
        // プレイしている間は一時停止のアイコン(一時停止中と編集中は再生)
        const bool show_pause = playing && !paused;
        if( bar_ui.has_class( m_pause_icon, "tool-hidden" ) == show_pause )
        {
            bar_ui.toggle_class( m_pause_icon, "tool-hidden", !show_pause );
            bar_ui.toggle_class( m_play_icon, "tool-hidden", show_pause );
        }
    }

    void editor_shell::set_game_input( bool active )
    {
        if( m_doc.has_class( m_game_content, "game-input" ) != active )
        {
            m_doc.toggle_class( m_game_content, "game-input", active );
        }
    }

    void editor_shell::show_panel( std::string_view id )
    {
        if( !m_dock.visible( id ) )
        {
            m_dock.show( id );
            save_layout();
            refresh_menu();
        }
    }

    void editor_shell::set_gizmo( gizmo_mode mode, gizmo_space space )
    {
        ui::document& bar_ui = m_bar.doc();
        for( const tool& t : m_tools )
        {
            const bool active = ( t.command == editor_command::gizmo_translate && mode == gizmo_mode::translate ) ||
                                ( t.command == editor_command::gizmo_rotate && mode == gizmo_mode::rotate ) ||
                                ( t.command == editor_command::gizmo_scale && mode == gizmo_mode::scale );
            if( bar_ui.has_class( t.box, "active" ) != active )
            {
                bar_ui.toggle_class( t.box, "active", active );
            }
        }
        const std::string_view label = m_texts( space == gizmo_space::world ? "toolbar.world" : "toolbar.local" );
        if( bar_ui.text( m_space_label ) != label )
        {
            bar_ui.set_text( m_space_label, label );
        }
    }

    void editor_shell::set_status( std::string_view selection, std::optional<float> fps )
    {
        m_status->set_selection( selection );
        m_status->set_fps( fps );
    }

    void editor_shell::set_document_status( std::string_view text ) { m_status->set_document( text ); }

    void editor_shell::set_log_counts( u64 warnings, u64 errors ) { m_status->set_log_counts( warnings, errors ); }

    void editor_shell::set_progress( std::optional<float> fraction, std::string_view text ) { m_status->set_progress( fraction, text ); }

    void editor_shell::set_document_commands( const document_commands& command_set )
    {
        if( command_set != m_document_commands )
        {
            m_document_commands = command_set;
            refresh_menu();
        }
    }

    void editor_shell::set_navigation_commands( const navigation_commands& command_set )
    {
        if( command_set != m_navigation_commands )
        {
            m_navigation_commands = command_set;
            refresh_menu();
        }
    }

    void editor_shell::set_lighting_commands( const lighting_commands& command_set )
    {
        if( command_set != m_lighting_commands )
        {
            m_lighting_commands = command_set;
            refresh_menu();
        }
    }

    void editor_shell::set_undo_state( std::string_view undo, std::string_view redo )
    {
        if( undo != m_undo_label || redo != m_redo_label )
        {
            m_undo_label = undo;
            m_redo_label = redo;
            refresh_menu();
        }
    }

    void editor_shell::set_scene_hint( std::string_view text )
    {
        if( m_doc.text( m_scene_hint ) != text )
        {
            m_doc.set_text( m_scene_hint, text );
        }
        if( m_doc.has_class( m_scene_hint, "status-hidden" ) != text.empty() )
        {
            m_doc.toggle_class( m_scene_hint, "status-hidden", text.empty() );
        }
    }

    void editor_shell::set_edit_state( bool has_selection )
    {
        if( has_selection != m_has_selection )
        {
            m_has_selection = has_selection;
            refresh_menu();
        }
    }

    void editor_shell::end_frame( glm::vec2 viewport, float scale, const ui::title_bar_state& window )
    {
        m_scale = std::max( scale, 0.01f );
        m_doc.update( viewport, scale, m_root.delta_time() );
        m_root.end_frame( viewport, scale );
        m_bar.end_frame( viewport, scale, window );
    }

    void editor_shell::paint( ui::draw_list& list ) const
    {
        m_doc.paint( list );
    }

    void editor_shell::paint_overlay( ui::draw_list& list ) const
    {
        m_root.paint( list );   // メニュー
        m_bar.paint( list );
    }

    void editor_shell::reset_layout()
    {
        m_dock.set_layout( m_workspaces[ m_workspace ].info->default_layout() );
        save_layout();
        refresh_menu();
    }

    std::string_view editor_shell::workspace() const noexcept { return m_workspaces[ m_workspace ].info->id; }

    ui::node editor_shell::workspace_tab( std::string_view id ) const noexcept
    {
        const auto it = std::ranges::find( m_workspaces, id, []( const workspace_entry& w ) { return w.info->id; } );
        return it != m_workspaces.end() ? it->tab : ui::node{};
    }

    void editor_shell::set_workspace( std::string_view id )
    {
        const auto it = std::ranges::find( m_workspaces, id, []( const workspace_entry& w ) { return w.info->id; } );
        if( it == m_workspaces.end() || static_cast<std::size_t>( it - m_workspaces.begin() ) == m_workspace )
        {
            return;
        }
        workspace_entry& from = m_workspaces[ m_workspace ];
        from.layout = m_dock.layout();
        from.saved = m_dock.saved_layout();
        m_doc.remove_class( from.tab, "active" );
        m_workspace = static_cast<std::size_t>( it - m_workspaces.begin() );
        m_doc.add_class( it->tab, "active" );
        m_dock.set_layout( it->layout );
        save_layout();
        refresh_menu();
    }

    void editor_shell::set_workspace_modified( std::string_view id, bool modified )
    {
        const auto it = std::ranges::find( m_workspaces, id, []( const workspace_entry& w ) { return w.info->id; } );
        if( it == m_workspaces.end() || it->modified == modified )
        {
            return;
        }
        it->modified = modified;
        const std::string_view title = m_texts( it->info->title );
        m_doc.set_text( it->title, modified ? std::format( "● {}", title ) : std::string( title ) );
    }

    bool editor_shell::workspace_modified( std::string_view id ) const noexcept
    {
        const auto it = std::ranges::find( m_workspaces, id, []( const workspace_entry& w ) { return w.info->id; } );
        return it != m_workspaces.end() && it->modified;
    }

    void editor_shell::toggle_panel( std::string_view id )
    {
        if( m_dock.shown( id ) )
        {
            m_dock.hide( id );
        }
        else
        {
            m_dock.show( id );
        }
        save_layout();
        refresh_menu();
    }

    void editor_shell::save_layout() const
    {
        if( m_layout_file.empty() )
        {
            return;
        }
        std::error_code ec;
        std::filesystem::create_directories( m_layout_file.parent_path(), ec );
        std::vector<workspace_layout> layouts;
        for( std::size_t i = 0; i < m_workspaces.size(); ++i )
        {
            layouts.push_back( { .workspace = std::string( m_workspaces[ i ].info->id ),
                                 .layout = i == m_workspace ? m_dock.saved_layout() : m_workspaces[ i ].saved } );
        }
        std::ofstream file( m_layout_file, std::ios::binary | std::ios::trunc );
        file << write_workspace_layouts( layouts );
        if( !file )
        {
            log_warning( "エディタの配置を書けません: {}", path_to_utf8( m_layout_file ) );
        }
    }

    ui::node editor_shell::tool_button( editor_command command ) const noexcept
    {
        const auto it = std::ranges::find( m_tools, command, &tool::command );
        return it != m_tools.end() ? it->box : ui::node{};
    }
}
