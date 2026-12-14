#pragma once

// ランタイム設定(元のアセットのフォルダの runtime.nrs。ne/asset/runtime_settings_file.h)をエディタで持つ(document_support が持ち、
// レンダーパイプラインのタブが使う)。値と、設定の .nrp の元ファイルだけを受け持つ(パネルに映すのは所有者。apply_runtime_pipeline())。
//
// - 読む: 作るときと、変換し終えたとき(assets_cooked()。書いた・元に戻した・外で書き換えた)
// - use_pipeline( file ): その .nrp(メタファイルの GUID)を設定に書く(asset_services の write。アセットの操作として元に戻せる)
// - GUID と元ファイルは、どちらの向きも元ファイル側で引く(メタファイルと、asset_services の find。変換を待たない)
// - revision(): 設定が替わるたびに進む(タブのマーク・パネルのパイプラインを見直す)
// - unsaved(): ランタイム設定のタブに未保存の変更がある(タブが毎フレーム知らせる。「ゲームで使う」は上書きしないよう押せない)

#include "ne/asset/asset_database.h"
#include "ne/asset/runtime_settings_file.h"
#include "ne/core/result.h"
#include "ne/editor/text_catalog.h"

#include "asset_services.h"
#include "pipeline_preview.h"

#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace ne::editor
{
    class editor_runtime_settings final : non_copyable
    {
    public:
        // assets は所有者が持つ(つなぐまでは空)
        editor_runtime_settings( std::filesystem::path source_root, const asset_services& assets, const text_catalog& texts );

        void connected();   // assets をつないだ: 設定の .nrp を引けるようになるので revision() を進める
        void reload();      // 元ファイルを読み直す(保存した・変換し終えた)
        const std::filesystem::path& file() const noexcept { return m_file; }   // runtime.nrs(元のアセットのフォルダが無ければ空)
        bool unsaved() const noexcept { return m_unsaved; }
        void set_unsaved( bool on ) noexcept { m_unsaved = on; }

        const asset::runtime_settings& settings() const noexcept { return m_settings; }
        u64 revision() const noexcept { return m_revision; }
        std::filesystem::path pipeline_file() const;   // 設定の .nrp の元ファイル(無い・引けなければ空)

        // その .nrp を設定にする(同じなら何もしない)。メタファイルが無い・書けなければエラー
        result<void> use_pipeline( const std::filesystem::path& pipeline );
        void assets_cooked( std::span<const asset::asset_entry> cooked );

        // .nrp の GUID(メタファイル。無ければ無し)
        static std::optional<guid> pipeline_id( const std::filesystem::path& pipeline );

    private:
        std::filesystem::path m_source_root;
        std::filesystem::path m_file;
        const asset_services& m_assets;
        const text_catalog& m_texts;
        bool m_unsaved = false;
        asset::runtime_settings m_settings;
        u64 m_revision = 0;
    };

    // 設定の .nrp の元ファイルの定義を preview の base にする(ほかのワークスペースのパネル)。引けない・読めなければ今のまま false
    bool apply_runtime_pipeline( const editor_runtime_settings& settings, pipeline_preview& preview );
}
