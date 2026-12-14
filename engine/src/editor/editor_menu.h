#pragma once

// エディタのメニューバーの中身(editor_shell が状態の変わったときに作り直す)。項目の id は actions の番号 + 1(0 は使わない)で、
// 選んだら actions[ id - 1 ] の頼みを editor_shell::commands() に出す。
//
// - ファイル: 保存・すべて保存・保存した状態に戻す(選んでいるタブ)・終了
// - 編集: 元に戻す・やり直す(できる操作の名前)、切り取り・コピー・貼り付け・子として貼り付け、複製・削除
// - 表示: ワークスペースごとの子のメニュー(パネルの表示のマークと、既定の配置に戻す)、選んだものにカメラを合わせる
// - ナビゲーション(ゲームが app::nav_module を使うときだけ): NavMesh を焼く、NavMesh・エージェントの表示と経路を試すのマーク
// - ライティング(ライトマップか環境マップの撮影を使えるときだけ): ライトマップを焼く・やめる、環境マップを作る

#include "editor_command.h"
#include "editor_workspaces.h"
#include "ne/editor/text_catalog.h"
#include "ne/ui/menu_bar.h"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    // ファイルメニューの項目を押せるか
    struct document_commands
    {
        bool save = false;
        bool save_all = false;
        bool revert = false;
        std::string save_target;   // 保存の対象(今のワークスペースで選んでいるタブの名前。空なら「保存」)

        bool operator==( const document_commands& ) const = default;
    };

    // ナビゲーションメニュー(available でなければ出さない)
    struct navigation_commands
    {
        bool available = false;
        bool bake = false;    // 焼ける(プレイしていない)
        bool shown = false;   // NavMesh を出している
        bool path = false;    // 経路を試している
        bool agents = false;  // エージェントを出している

        bool operator==( const navigation_commands& ) const = default;
    };

    // ライティングメニュー(lightmaps も environments も false なら出さない)
    struct lighting_commands
    {
        bool lightmaps = false;              // ライトマップを使える
        bool bake = false;                   // ベイクできる(プレイしていない)
        bool cancel = false;                 // ベイクしている
        bool environments = false;           // 環境マップを撮れる(environment_capture が登録されている)
        bool capture = false;                // 撮れる(プレイしていない・撮っていない)

        bool operator==( const lighting_commands& ) const = default;
    };

    struct editor_menu_state
    {
        struct workspace
        {
            const workspace_info* info = nullptr;
            std::vector<bool> shown;   // info->panels と同じ並び: 出している(マークを付ける)
        };
        std::vector<workspace> workspaces;
        document_commands file;
        navigation_commands navigation;
        lighting_commands lighting;
        bool has_selection = false;
        std::string_view undo;   // 元に戻せる操作の名前(空ならできない)
        std::string_view redo;
    };

    // actions を作り直して、メニューバーの中身を返す
    std::vector<ui::menu_bar_item> build_editor_menu( const editor_menu_state& state, const text_catalog& texts, std::vector<editor_action>& actions );
}
