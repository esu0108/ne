#pragma once

// アセットの操作から見たエディタ(editor_app.cpp が持つ。テストできるように分けている)。
//
// - 開いているタブ: pinned()(付いていけない: プレイしている間のシーン)・release()(確認せずに閉じる。シーンは閉じない)・
//   moved()(document_manager::files_moved() でタブを付いていかせる)
// - moved() はほかにも: ワークスペースが開くゲームのファイル(UI。game_files)を付いていかせ、ゲームのコード(code_folders)の
//   中の古い名前("models/cube.gltf" など。asset_reference_index)をログで知らせる(コードは書き換えない)
// - 元に戻す・やり直すが効く履歴: アセットのパネルの中身を最後に押していればアセットの操作、ほかは選んでいる対象。
//   panel_pressed() に押したパネルを渡す(メニューを開いている間・タイトルバー・ステータスバーは渡さない: 編集メニューから戻せるように)

#include "asset_operations.h"
#include "asset_reference_index.h"
#include "document_manager.h"

#include "ne/editor/text_catalog.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    struct editor_workspace_desc
    {
        document_manager& documents;
        const text_catalog& texts;
        std::filesystem::path source_root;
        std::vector<std::filesystem::path*> game_files;   // ワークスペースが開くゲームのファイル(UI。動いたら書き換える。パイプラインはランタイム設定の GUID で引く)
        std::vector<std::filesystem::path> code_folders;   // ゲームのコード(editor_project.txt の code=)
    };

    class editor_workspace final : public asset_workspace
    {
    public:
        explicit editor_workspace( const editor_workspace_desc& desc );

        bool pinned( const std::filesystem::path& file ) const override;
        bool release( const std::filesystem::path& file ) override;
        void moved( const asset_moves& moves ) override;

        // 元に戻す・やり直すが効く履歴
        void panel_pressed( std::string_view panel );   // 押したパネルの名前(空なら変えない)
        void focus_assets() noexcept { m_assets_focused = true; }   // アセットの操作をした(タブのボタンから。続く Ctrl+Z で戻せるように)
        bool assets_focused() const noexcept { return m_assets_focused; }
        edit_history& current_history( edit_history& assets ) const;   // assets はアセットのパネルの履歴

    private:
        document_manager& m_documents;
        const text_catalog& m_texts;
        std::filesystem::path m_source_root;
        std::vector<std::filesystem::path*> m_game_files;
        asset_reference_index m_references;   // ゲームのコードの中の名前
        bool m_assets_focused = false;
    };
}
