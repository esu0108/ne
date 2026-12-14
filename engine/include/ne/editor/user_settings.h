#pragma once

// ツール(ランチャーとエディタ)の、使う人ごとの設定。%LOCALAPPDATA%\ne\settings.txt(platform::user_data_directory())に置き、
// ランチャーの「設定」で変える。エディタは起動するときに読む。
//
// ファイルは「キー = 値」の行(# で始まる行と空行は飛ばす)。読めない値はログに出して既定にし、知らないキーはそのまま書き戻す
// (新しいバージョンのツールが足した設定を、古いバージョンが消さないように)。
//
//   language = ja                 UI の言語(BCP 47)。無いか空なら OS の言語
//   ui_scale = 1.25               UI の大きさ(ui_scales のどれか。DPI に掛ける)
//   project_folder = C:/games     新しいプロジェクトを置く場所の既定(無いか空なら最近のプロジェクトの親)
//   assets_view = tree            エディタのアセットのパネルの見せ方(tree / icons)
//   code_editor = visual_studio   ランチャーの「… で開く」で使う IDE(visual_studio / vscode)
//   project_order = recent        ランチャーのプロジェクトの一覧の並べ方(recent: 最近使った順 / name: 名前順)
//   preview_volume = 0.8          エディタの音のタブの試聴の音量(0〜1)
//   preview_muted = false         試聴をミュートする

#include "ne/core/result.h"
#include "ne/core/types.h"

#include <array>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ne::editor
{
    enum class code_editor : u8
    {
        visual_studio,
        vscode,
    };

    enum class project_order : u8
    {
        recent,
        name,
    };

    inline constexpr std::array<float, 5> ui_scales = { 0.9f, 1.0f, 1.1f, 1.25f, 1.5f };

    struct user_settings
    {
        std::string language;                         // 表示の言語(空なら OS の言語)
        float ui_scale = 1.0f;
        std::filesystem::path project_folder;         // 新しいプロジェクトを作るフォルダ(空なら最近のプロジェクトの親)
        bool assets_icons = false;                    // アセットのパネルをアイコンのセルで見せる(false なら一覧)
        code_editor ide = code_editor::visual_studio;
        project_order order = project_order::recent;
        float preview_volume = 1.0f;                  // アセットのプレビューの音量(0〜1)
        bool preview_muted = false;
        std::vector<std::pair<std::string, std::string>> unknown;   // 知らないキーと値(そのまま書き戻す)
    };

    // <platform::user_data_directory()>/settings.txt(置き場が無ければ空)
    std::filesystem::path user_settings_path();

    // 使う人ごとの設定を読む(ファイルが無ければ既定の設定)
    user_settings load_user_settings( const std::filesystem::path& file );
    result<void> save_user_settings( const std::filesystem::path& file, const user_settings& settings );

    // 設定のファイルを読み直し、change で変えて書く(ランチャーやほかのツールが書いたものを消さないように。書けなければログに出す)
    void update_user_settings( const std::function<void( user_settings& )>& change );

    // 使う UI の言語: settings.language か、空なら os_language(platform::ui_language())
    std::string effective_language( const user_settings& settings, std::string_view os_language );
}
