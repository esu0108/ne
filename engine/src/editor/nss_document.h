#pragma once

// スタイルシートのファイル(.nss)を editor_document として開く(document_manager が開く。UI のワークスペースのタブ)。
//
// タブの中を 2 つの列に分ける(ui::split_view):
// - 左の列: 規則の一覧(セレクターと行。押すと選ぶ、× で消す)。一番下の入力フィールドに書いて Enter で空の規則を足す
// - 右の列: 選んだ規則。セレクターの入力フィールド(Enter か外を押すと決める)と nss_rule_view(値を直す・宣言を足す・消す)。
//   同じ規則の後の宣言に上書きされた宣言は取り消し線、読めない宣言は警告の色
// 直すと文字の変えた所だけを書き換える(nss_source)。元に戻せ、保存でファイルに書く。
// ファイルを外で書き換えたら読み直す(直していない間だけ。選んだ規則は同じ番号なら残す)

#include "ne/ui/split_view.h"
#include "ne/ui/text_field.h"

#include "field_commit.h"
#include "color_picker.h"
#include "nss_rule_view.h"
#include "nss_source.h"
#include "shared_style_sheet.h"
#include "text_file_document.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ne::editor
{
    inline constexpr std::string_view style_asset_type = "style";   // .nss(ne_cook の種類)

    struct nss_document_desc
    {
        const document_host& host;
        std::string panel;
        std::filesystem::path file;
    };

    class nss_document final : public text_file_document
    {
    public:
        explicit nss_document( nss_document_desc desc );
        ~nss_document() override;
        nss_document( nss_document&& ) = delete;
        nss_document& operator=( nss_document&& ) = delete;

        std::span<const std::string> panels() const noexcept override { return m_panels; }
        std::string file_name() const override;
        std::string status() const override;
        void update( float delta_time ) override;
        void process( const editor_frame& frame ) override;
        bool typing() const override;
        bool interacting() const override;   // 数・色をドラッグしている(元に戻すを 1 つにまとめる)

        // 調べる・テスト用
        static std::string_view style_text() noexcept;
        const nss_source& source() const noexcept { return m_source; }
        const std::vector<std::string>& messages() const noexcept { return m_messages; }
        std::optional<u32> selected() const noexcept { return m_selected; }
        void select( std::optional<u32> rule );
        ui::node rule_row( u32 rule ) const noexcept;
        ui::node remove_rule_button( u32 rule ) const noexcept;
        ui::text_field& new_rule() noexcept { return *m_new_rule; }
        ui::text_field* selector_field() noexcept { return m_selector.get(); }
        nss_rule_view* rule_view() noexcept { return m_view.get(); }

    private:
        struct row
        {
            ui::node box;
            ui::node selector;
            ui::node line;
            ui::node remove;
        };

        void text_changed() override;   // 読み直し、一覧と右の列を作り直す
        bool read_failed( std::string_view reason ) override;
        void rebuild_list();   // 一覧を規則に合わせる(行は使い回す)
        void rebuild_detail();
        void apply( const nss_rule_edit& edit );
        void check_messages();
        void show_messages();

        ui::document& m_doc;
        ui::interaction& m_input;
        const text_catalog& m_texts;
        ui::clipboard* m_clipboard;
        color_picker m_picker;   // 規則の色を選ぶポップアップ(規則のフィールドを作り直しても開いたまま。毎フレーム process())
        std::vector<std::string> m_panels;
        nss_source m_source;
        std::string m_parsed_text;   // m_source を読んだ文字(次に変えたとき、変わった規則だけ読み直す)
        std::vector<std::string> m_messages;
        float m_check_delay = 0.0f;   // 0 より大きければ、この秒数の後に知らせを作り直す(規則の中を打っている間は全体を読まない)
        shared_style_sheet m_sheet;
        shared_style_sheet m_rule_sheet;
        ui::split_view m_split;
        ui::node m_list;
        ui::node m_message;
        ui::node m_detail;
        std::unique_ptr<ui::text_field> m_new_rule;
        std::unique_ptr<ui::text_field> m_selector;
        std::string m_selector_original;
        field_commit m_selector_commit;
        std::unique_ptr<nss_rule_view> m_view;
        std::vector<row> m_rows;
        std::optional<u32> m_selected;
        bool m_detail_dirty = false;
    };
}
