#pragma once

// エディタのコマンドとキーの割り当て(editor_app.cpp だけが使う)。機能ごとに、触る相手だけを受け取って登録する。
// 受け取った相手はコマンドより長く生きること(エディタのメンバーで、m_commands より先に作るもの)

#include "ne/editor/gizmo.h"
#include "ne/editor/selection.h"

#include "console_panel.h"
#include "document_manager.h"
#include "edit_history.h"
#include "editor_commands.h"
#include "editor_documents.h"
#include "editor_shell.h"
#include "environment_capture_tool.h"
#include "lightmap_tool.h"
#include "nav_tool.h"
#include "play_controller.h"
#include "scene_tab.h"
#include "scene_viewport.h"

#include <functional>

namespace ne::platform
{
    class window;
}

namespace ne::editor
{
    void add_window_commands( editor_commands& commands, platform::window& window );   // 終わる
    // 保存・すべて保存・戻す・元に戻す・やり直す(history: いま効く履歴)と、そのキー
    void add_file_commands( editor_commands& commands, document_manager& documents, std::function<edit_history&()> history );
    // 配置を戻す・ワークスペース・パネルの表示と、ワークスペースのキー(Ctrl+1〜4)
    void add_layout_commands( editor_commands& commands, editor_shell& shell, editor_documents& documents );
    void add_gizmo_commands( editor_commands& commands, gizmo& tools );   // 移動・回転・拡大・切り替え・座標系と、そのキー
    void add_play_commands( editor_commands& commands, play_controller& controller );   // 再生・一時停止・停止
    // 切り取り・コピー・貼り付け・複製・削除・選んだものを映すと、そのキー
    void add_selection_commands( editor_commands& commands, hierarchy_panel& hierarchy, selection& selected, scene_viewport& viewport );
    // NavMesh を焼く(シーンのファイルの隣に。プレイしている間はできない)・表示の切り替え
    void add_navigation_commands( editor_commands& commands, nav_tool& navigation, const scene_tab& scene_doc, const play_session& session );
    void add_lighting_commands( editor_commands& commands, lightmap_tool& lightmap, environment_capture_tool& captures, const scene_tab& scene_doc,
                                const play_session& session );
    void add_log_commands( editor_commands& commands, editor_shell& shell, console_panel& console );   // ログをコンソールで見せる
}
