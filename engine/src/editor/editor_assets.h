#pragma once

// エディタのアセット(editor_app.cpp だけが使う): プレイしている間の元ファイルの読み直し(source_reloader)・その場の変換(asset_cooker)・
// アセットのパネル。
//
// 1 フレーム:
//   const auto cooked = assets.take_cooked();   // 変換し終えたもの(マテリアルは描いているものを入れ替える。ほかへ配るのは呼ぶ側)
//   assets.process( panel_frame );              // パネル(見せ方を変えたら設定に残す)
//   assets.handle_requests( viewport, selected );  // 開く頼みはタブで開き、置けるものを置く
//
// - 壊れる順: パネル → 変換 → 読み直し(読み直しはゲームより長く生かす)

#include "ne/app/application.h"
#include "ne/app/runtime.h"
#include "ne/editor/selection.h"

#include "asset_cooker.h"
#include "assets_panel.h"
#include "editor_documents.h"
#include "editor_frame.h"
#include "editor_project.h"
#include "editor_ui.h"
#include "source_reloader.h"

#include <filesystem>
#include <string_view>
#include <vector>

namespace ne::editor
{
    class scene_viewport;

    class editor_assets final : non_copyable
    {
    public:
        editor_assets( app::runtime& rt, editor_ui& editor_widgets, const editor_project& opened_project, editor_documents& documents );

        assets_panel& panel() noexcept { return m_panel; }
        const assets_panel& panel() const noexcept { return m_panel; }

        bool request_cook( std::string_view source ) { return m_cooker.request( source ); }   // 元のアセットのフォルダからのパス。変換されるなら true
        void poll_sources( float delta_time ) { m_reloader.poll( delta_time ); }      // プレイしている間に変わった元ファイルを読み直す

        // その場で変換し終えたもの(とできなかったもの)。保存したマテリアルは描いているものを入れ替え、パネルの一覧とステータスバーの進み具合を直す
        cook_results take_cooked();
        void process( const editor_frame& frame );
        // 開く頼みはタブで開く。置けるもののダブルクリック・メニューはルートの最後に。ドラッグはヒエラルキーの上なら
        // 落とした所、シーンのパネルの上なら地面の上に。置けるのはプレハブとメッシュ(ne/editor/asset_placement.h。
        // ほかの種類はインスペクタのフィールドが受け取る)
        void handle_requests( const scene_viewport& viewport, selection& selected );

    private:
        // アセットに取り込むファイルを選ぶ(変換できる拡張子で絞る。選び終わるまで止まる)
        std::vector<std::filesystem::path> choose_import_files() const;

        app::runtime& m_rt;
        editor_ui& m_ui;
        const editor_project& m_project;
        editor_documents& m_documents;
        source_reloader m_reloader;   // プレイしている間のアセットの読み直し(ゲームの ui_screen など。ゲームより長く生かす)
        asset_cooker m_cooker;        // 作った・取り込んだアセットをその場で変換する(アセットのパネルより長く生かす)
        assets_panel m_panel;
    };
}
