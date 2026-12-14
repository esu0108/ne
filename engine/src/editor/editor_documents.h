#pragma once

// エディタの開いている対象(editor_app.cpp が持つ): タブで開いた対象(document_manager)・シーンのタブ(scene_tab)・
// 元に戻すが効く履歴(editor_workspace)と、ゲームのファイル(パイプライン・UI)の場所。
//
// - 作った後に connect() で、ほかのウィジェットの状態と結び付ける(再生・アセットの変換は後から作るので)。結び付けるまでは、プレイしていない
//   ものとし、保存の知らせは捨てる
// - open(): 種類のワークスペースに切り替えてから開く(アセットのダブルクリック・タブの求め)。失敗はログに出る
// - switch_to(): ワークスペースを切り替え、そのワークスペースで開く既定のファイルを開く。開く種類のワークスペースへも同じく切り替える
//   (外枠の配置と document_manager の選んでいる対象を一緒に。ワークスペースを替えるのはこの 2 つだけ)
// - choose_history() / current_history(): 押したパネルで、元に戻すが効く履歴を決める
// - show_state(): ステータスバー・ファイルメニュー・ウィンドウの題(どれかが未保存なら前に ●)
// - 壊れる順: シーンのタブ → 開いている対象 → 履歴(履歴は開いている対象とゲームのファイルを参照で持つ)

#include "ne/app/application.h"
#include "ne/app/runtime.h"
#include "ne/editor/selection.h"

#include "document_manager.h"
#include "document_support.h"
#include "edit_history.h"
#include "editor_frame.h"
#include "editor_project.h"
#include "editor_ui.h"
#include "editor_workspace.h"
#include "scene_tab.h"

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace ne::editor
{
    class editor_commands;

    struct editor_documents_desc
    {
        app::runtime& rt;
        editor_ui& ui;
        const editor_project& project;
        selection& selected;
        document_support& support;             // 種類が分け合うもの(これより長く生かす)
        std::filesystem::path scene_path;      // シーンのファイル(空なら保存できない)
        bool scene_wanted = false;             // ゲームがシーンのファイルを使う(保存先が無ければステータスバーに出す)
        std::string title;                     // ウィンドウの題(未保存なら ● を付ける)
        std::filesystem::path ui_path;         // ゲームの UI のファイル(.nui。空なら無し)
    };

    // ほかのウィジェットの状態(connect() で結び付ける)
    struct document_hooks
    {
        std::function<bool()> playing;                                   // プレイしている(シーンは保存も戻すもできない)
        std::function<bool( std::string_view )> cook;                   // 保存した元ファイルを変換し直す(元のアセットのフォルダからのパス)。頼めたら true
    };

    class editor_documents final : non_copyable
    {
    public:
        explicit editor_documents( const editor_documents_desc& desc );

        void connect( document_hooks hooks ) { m_hooks = std::move( hooks ); }

        document_manager& manager() noexcept { return m_documents; }
        const document_manager& manager() const noexcept { return m_documents; }
        scene_tab& scene() noexcept { return m_scene_doc; }
        const scene_tab& scene() const noexcept { return m_scene_doc; }
        editor_workspace& workspace() noexcept { return m_workspace; }

        void open( std::string_view asset_type, const std::filesystem::path& file, std::string_view anchor );
        void open_asset( const asset::asset_entry& entry );   // 元のアセットのフォルダの下のファイルを
        void switch_to( std::string_view name );                // ワークスペースの名前

        void process( const editor_frame& frame );   // 開いている対象の中身と、対象が求めた別の対象(翻訳 → ローカライズ)

        // パネルの中身を押したら決める(メニューを開いている間・タイトルバー・ステータスバーを押しても変えない。編集メニューから戻せるように)
        void choose_history( const platform::input_state& input );
        edit_history& current_history( edit_history& assets );   // assets はアセットのパネルの履歴
        void show_history( const edit_history& history );        // 編集メニューの「元に戻す: …」

        void show_state( const editor_commands& commands );

    private:
        void enter( std::string_view name );   // 外枠の配置と、選んでいる対象(document_manager)を一緒に切り替える

        app::runtime& m_rt;
        editor_ui& m_ui;
        const editor_project& m_project;
        document_support& m_support;
        document_hooks m_hooks;          // m_scene_doc と種類が呼ぶ(先に作る)
        editor_workspace m_workspace;   // 元に戻すが効く履歴(後の m_documents・m_ui_path を参照で持つ)
        std::filesystem::path m_ui_path;   // UI のワークスペースが開く(ファイルが動けば m_workspace が書き換える)
        document_manager m_documents;  // 開いている対象(開いたものはタブとヒエラルキー・インスペクタの中身を持つ)
        scene_tab m_scene_doc;         // シーン(ファイル・元に戻す・ヒエラルキーとインスペクタの中身。m_documents より先に壊れる)
        std::string m_title;           // ウィンドウの題(未保存なら ● を付ける)
        std::string m_shown_title;
    };
}
