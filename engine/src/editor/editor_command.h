#pragma once

// エディタのコマンドの名前(メニュー・タイトルバーのボタン・キー)。editor_shell が押されたものを返し、editor_commands が動かす

#include "ne/core/log.h"
#include "ne/core/types.h"

#include <optional>
#include <string>

namespace ne::editor
{
    enum class editor_command : u8
    {
        quit,
        save_document,
        save_all_documents,
        revert_document,
        undo,
        redo,
        reset_layout,      // workspace のワークスペースの配置を既定に(空なら今のもの)
        toggle_panel,      // panel が出す・閉じるパネル(workspace があれば先にそこへ切り替える)
        gizmo_translate,
        gizmo_rotate,
        gizmo_scale,
        toggle_space,
        play,
        pause,             // 一時停止・再開(タイトルバーでは再生のボタンが兼ねる)
        stop,
        show_log,          // ステータスバーの警告・エラーの数を押した(log がその重さ)
        cut,               // 編集メニュー: 選んでいるものを
        copy,
        paste,
        paste_as_child,
        duplicate,
        delete_selection,
        frame_selected,    // 表示メニュー: 選んだものにシーンのカメラを合わせる(F)
        cycle_gizmo,       // ギズモの種類を順に替える(Tab)
        switch_workspace,  // ワークスペースのタブ・Ctrl+数字(workspace に切り替える)
        bake_nav_mesh,     // ナビゲーションメニュー: シーンの NavMesh を焼く
        toggle_nav_mesh,   // NavMesh を出す・隠す
        toggle_nav_path,   // 経路を試す(シーンのパネルで始点と終点をクリック)
        toggle_nav_agents, // エージェント(nav_agent)を出す・隠す
        bake_lightmaps,    // ライティングメニュー: シーンのライトマップをベイクする
        cancel_lightmaps,  // ベイクをやめる
        capture_environments,   // シーンの環境マップを撮る(environment_capture を持つもの全部)
    };

    struct editor_action
    {
        editor_command command = editor_command::quit;
        // コマンドの引数(使うコマンドだけが読む)
        std::string panel;                // toggle_panel: 出す・閉じるパネル
        std::string workspace;            // switch_workspace: 切り替える先。toggle_panel・reset_layout: 先に切り替える(空なら今のもの)
        std::optional<log_level> log;     // show_log: 出すログの重さ
    };
}
