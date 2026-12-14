#pragma once

// エディタの外枠(editor_ui が持つ): 自分で描くタイトルバー(メニュー・再生のボタン・ギズモの切り替え・ウィンドウのボタン)、
// その下のワークスペースのタブ、ドッキングの領域(ui::dock_space)、下のステータスバー。
// 入力の振り分け(ui::ui_root)と、配置の保存(%LOCALAPPDATA%\ne\editor_layout.txt)も持つ。
//
// - ワークスペース(シーン・レンダーパイプライン・UI …。editor_workspaces.h): 作業ごとのドッキングの配置。パネルは 1 つの dock_space に登録した
//   ままで、切り替えると配置だけを差し替える(パネルの中身は消さずに動かす)。配置はワークスペースごとに残す。タブを押すと
//   commands() に switch_workspace(panel がワークスペースの名前)を出し、エディタが set_workspace() する。起動したときはシーン
//
// - シーンとゲームのパネルの中身は 3D の画面の画像(app::view_target に描いたもの。set_scene_image() / set_game_image())。
//   ポインタはその上では UI に渡さない(シーンはギズモ・クリックで選ぶ・視点へ、ゲームはプレイしているゲームへ)
// - インスペクタのパネルの中身は inspector_panel が作る(inspector_area() はその四角)
// - ヒエラルキー・コンソール・アセットのパネルの中身(panel_content())は空(hierarchy_panel・console_panel・assets_panel が作る)
// - 押されたメニューとボタンは commands() で返す(エディタが動く)

#include "editor_command.h"
#include "editor_menu.h"
#include "editor_workspaces.h"
#include "shared_style_sheet.h"
#include "status_bar.h"
#include "ne/editor/gizmo.h"
#include "ne/editor/text_catalog.h"
#include "ne/platform/input.h"
#include "ne/platform/title_bar.h"
#include "ne/ui/dock.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/menu_bar.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/title_bar.h"
#include "ne/ui/ui_root.h"

#include <array>
#include <filesystem>
#include <optional>
#include <utility>
#include <string>
#include <string_view>
#include <vector>

namespace ne::ui
{
    class draw_list;
    class font_library;
}

namespace ne::editor
{
    class editor_shell final : non_copyable
    {
    public:
        // layout_file: 配置を残すファイル(空なら残さない)
        editor_shell( ui::text_system& text, const text_catalog& texts, std::filesystem::path layout_file );
        ~editor_shell();
        editor_shell( editor_shell&& ) = delete;
        editor_shell& operator=( editor_shell&& ) = delete;

        void set_fonts( const ui::font_library& fonts );
        ui::ui_root& root() noexcept { return m_root; }
        // app::input_focus に渡す(カーソルの形と IME)
        const ui::interaction& bar_input() const noexcept { return m_bar.input(); }
        const ui::interaction& input() const noexcept { return m_input; }
        ui::interaction& input() noexcept { return m_input; }
        const platform::input_state& layer_input() const noexcept { return m_root.input( m_shell_layer ); }   // 外枠のレイヤーの入力
        // パネルの中身の要素(ドッキングで動いても同じ要素)
        ui::node panel_content( std::string_view id ) const noexcept;

        // --- 1 フレーム ---
        // 入力を振り分け、タイトルバー・メニュー・ドッキングを動かす。押されたものは commands()
        void begin_frame( const platform::input_state& raw, float delta_time );
        const std::vector<editor_action>& commands() const noexcept { return m_commands; }
        ui::title_bar_action window_action() const noexcept { return m_bar.action(); }

        // ポインタが 3D の画面(シーンのパネルの中身)の上にあり、どの UI も使っていない
        bool scene_pointer() const noexcept { return m_scene_pointer; }
        // インスペクタのパネルの中身(論理ピクセル。直前のレイアウト)。閉じているか別のタブなら無し
        std::optional<ui::rect> inspector_area() const noexcept;
        // シーンのパネルの中身(物理ピクセル。直前のレイアウト)。閉じているか別のタブなら無し
        std::optional<ui::rect> scene_area() const noexcept;
        // シーンのパネルに出す 3D の画面(bindless の番号。shader::invalid_index なら出さない。変わったときだけ書き換える)
        void set_scene_image( u32 texture, glm::vec2 size );
        // ゲームのパネルの中身(物理ピクセル。直前のレイアウト)と、そこに出す画面
        std::optional<ui::rect> game_area() const noexcept;
        void set_game_image( u32 texture, glm::vec2 size );
        // 再生のボタン: 押せるか(can_play)、プレイしているか、一時停止か。プレイしている間(一時停止していない)は一時停止のアイコンを出す。
        // ゲームが入力を受けているならゲームのパネルに枠
        void set_play_state( bool can_play, bool playing, bool paused );
        void set_game_input( bool active );
        void show_panel( std::string_view id );   // 出して選ぶ(配置を残す)

        // 見た目にコピーする: ギズモの向きと座標系、選んでいるもの(ステータスバー)、FPS(エディタはプレイしている間だけ渡す)
        void set_gizmo( gizmo_mode mode, gizmo_space space );
        void set_status( std::string_view selection, std::optional<float> fps );   // fps が無ければ FPS を出さない
        // 選んでいる対象のファイル・保存の結果(ステータスバー)と、ファイルメニューの保存・すべて保存・元に戻すを押せるか
        void set_document_status( std::string_view text );
        // 進み具合(アセットの変換。fraction が無ければ隠す)
        void set_progress( std::optional<float> fraction, std::string_view text );
        void set_document_commands( const document_commands& command_set );
        void set_navigation_commands( const navigation_commands& command_set );   // ナビゲーションメニュー
        void set_lighting_commands( const lighting_commands& command_set );       // ライティングメニュー
        // 編集メニューの元に戻す・やり直す(項目の文字。空なら押せない)
        void set_undo_state( std::string_view undo, std::string_view redo );
        // 編集メニューの切り取り・コピー・複製・削除・子として貼り付けを押せるか(選んでいるものがある)
        void set_edit_state( bool has_selection );
        // シーンのパネルの左下に出す文字(空なら隠す。カメラの速さ)
        void set_scene_hint( std::string_view text );
        // ステータスバーの警告とエラーの数(0 なら隠す。押すと show_log)
        void set_log_counts( u64 warnings, u64 errors );

        // 並べる(ほかの UI の end_frame() の前でよい)。title_bar_layout() は後で window::set_title_bar_layout() に
        void end_frame( glm::vec2 viewport, float scale, const ui::title_bar_state& window );
        const platform::title_bar_layout& title_bar_layout() const noexcept { return m_bar.layout(); }
        // 外枠を描く(ドッキングとステータスバー)。ポップアップとタイトルバーは paint_overlay() で、ほかの UI の後に
        void paint( ui::draw_list& list ) const;
        void paint_overlay( ui::draw_list& list ) const;

        // ワークスペース
        std::string_view workspace() const noexcept;   // 今のもの
        void set_workspace( std::string_view id );     // 切り替える(今の配置を覚えて、そのワークスペースの配置にする)
        ui::node workspace_tab( std::string_view id ) const noexcept;
        // 未保存のタブのあるワークスペース(タブの題の前に ●)
        void set_workspace_modified( std::string_view id, bool modified );
        bool workspace_modified( std::string_view id ) const noexcept;

        void reset_layout();   // 今のワークスペースの配置を既定に
        void toggle_panel( std::string_view id );

        // テスト・調べる用
        ui::dock_space& dock() noexcept { return m_dock; }
        ui::document& doc() noexcept { return m_doc; }
        ui::document& bar_doc() noexcept { return m_bar.doc(); }
        ui::menu_bar& menu() noexcept { return m_menu; }
        ui::node tool_button( editor_command command ) const noexcept;
        ui::node status_errors() const noexcept { return m_status->errors(); }
        ui::node status_fps() const noexcept { return m_status->fps(); }
        ui::node status_progress() const noexcept { return m_status->progress(); }
        ui::node status_progress_fill() const noexcept { return m_status->progress_fill(); }
        ui::node status_progress_text() const noexcept { return m_status->progress_text(); }

    private:
        struct tool
        {
            editor_command command;
            ui::node box;
        };

        void build_title_bar();
        void build_workspace_bar();
        void build_panels();
        void load_layouts();
        void build_status_bar();
        void refresh_menu();
        void read_tools();
        void read_menu();
        void save_layout() const;
        bool shell_hit( glm::vec2 point ) const;

        struct workspace_entry
        {
            const workspace_info* info = nullptr;
            ui::dock_layout layout;   // 選んでいないときの配置(開いたファイルのタブも含む)
            ui::dock_layout saved;    // 同じく、残す配置
            ui::node tab;
            ui::node title;          // タブの題の文字
            bool modified = false;   // 未保存のタブがある(題の前に ●)
        };

        const text_catalog& m_texts;
        std::filesystem::path m_layout_file;
        ui::ui_root m_root;
        ui::title_bar m_bar;
        ui::document m_doc;
        ui::interaction m_input;
        shared_style_sheet m_sheet;
        ui::ui_layer m_shell_layer = ui::no_layer;
        ui::ui_layer m_bar_layer = ui::no_layer;
        ui::menu_bar m_menu;
        ui::node m_body;
        ui::dock_space m_dock;
        ui::node m_workspace_bar;
        std::vector<workspace_entry> m_workspaces;
        std::size_t m_workspace = 0;
        std::vector<editor_action> m_menu_actions;   // メニューの項目の id - 1 → 頼み(refresh_menu() で作り直す)
        document_commands m_document_commands;
        navigation_commands m_navigation_commands;
        lighting_commands m_lighting_commands;
        std::string m_undo_label;
        std::string m_redo_label;
        bool m_has_selection = false;
        bool m_layout_dirty = false;   // ドッキングの配置を変えたが、まだ残していない(ドラッグ中)
        std::optional<status_bar> m_status;   // 下のステータスバー(作る順で並ぶので build_status_bar() で)
        ui::node m_space_label;
        ui::node m_play_icon;    // 再生のボタンの中: 再生と一時停止のアイコン(どちらかを出す)
        ui::node m_pause_icon;
        // パネルの中身の画像(変わったときだけ書き換える)
        struct panel_image
        {
            ui::node node;
            u32 texture = ~0u;
            glm::vec2 size = glm::vec2( -1.0f );
        };
        void show_image( panel_image& panel_icon, u32 texture, glm::vec2 size );
        panel_image m_scene_image;
        panel_image m_game_image;
        ui::node m_game_content;
        ui::node m_scene_hint;
        std::vector<std::pair<std::string_view, ui::node>> m_contents;
        std::vector<tool> m_tools;
        std::vector<editor_action> m_commands;
        bool m_scene_pointer = false;
        float m_scale = 1.0f;
    };
}
