#pragma once

// エディタのパネルとワークスペースの表、ワークスペースの既定の配置、配置のファイルの読み書き(editor_shell が使う)。
//
// - パネル(panels): ドッキングに登録する名前と、表示メニューのテキストのキー
// - ワークスペース(workspaces): タブの順(Ctrl+1〜9)。題・アイコン・表示メニューの子のメニューに並べるパネル・既定の配置。
//   アセットの種類ごとに開くワークスペースが決まる(document_kinds.cpp)。保存・元に戻すは今のワークスペースで選んでいるタブに
// - 配置のファイル(editor_layout.txt): ワークスペースごとに「workspace 名前」の行と、その配置(ui::dock_layout::save())の行。
//   見出しの無い行と、知らないワークスペースの行は読み飛ばす

#include "ne/core/types.h"
#include "ne/ui/dock.h"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    // パネルの名前(配置の保存にも使う)
    namespace panels
    {
        inline constexpr std::string_view scene = "scene";
        inline constexpr std::string_view game = "game";
        inline constexpr std::string_view hierarchy = "hierarchy";
        inline constexpr std::string_view inspector = "inspector";
        inline constexpr std::string_view console = "console";
        inline constexpr std::string_view assets = "assets";
        inline constexpr std::string_view profiler = "profiler";     // GPU プロファイラ(pipeline_timeline)
    }

    // ワークスペースの名前(配置の保存にも使う)
    namespace workspaces
    {
        inline constexpr std::string_view scene = "scene";
        inline constexpr std::string_view pipeline = "pipeline";
        inline constexpr std::string_view ui = "ui";                 // .nui と .nss
        inline constexpr std::string_view localization = "localization";
        inline constexpr std::string_view audio = "audio";
        inline constexpr std::string_view model = "model";
        inline constexpr std::string_view material = "material";
        inline constexpr std::string_view input = "input";         // 入力の割り当て
        inline constexpr std::string_view runtime = "runtime";     // ランタイム設定
    }

    struct panel_info
    {
        std::string_view id;
        std::string_view title;   // テキストのキー
    };

    struct workspace_info
    {
        std::string_view id;
        std::string_view title;                     // テキストのキー
        std::string_view icon;                      // タブのアイコン(ne/ui/icons.h)
        std::span<const std::string_view> panels;   // 表示メニューの子のメニューに並べるパネル
        ui::dock_layout ( *default_layout )();      // 既定の配置
    };

    std::span<const panel_info> panel_table() noexcept;           // 登録する順
    std::string_view panel_title( std::string_view id ) noexcept;  // テキストのキー(知らなければ空)
    std::span<const workspace_info> workspace_table() noexcept;   // タブの順
    const workspace_info* find_workspace( std::string_view id ) noexcept;

    // 配置のファイル
    struct workspace_layout
    {
        std::string workspace;
        ui::dock_layout layout;
    };
    struct workspace_layouts_read
    {
        std::vector<workspace_layout> layouts;   // 読めたもの(ファイルの順。空の配置は入れない)
        std::vector<std::string> errors;         // 読めなかった配置の理由
    };
    workspace_layouts_read read_workspace_layouts( std::string_view text );
    std::string write_workspace_layouts( std::span<const workspace_layout> layouts );
}
