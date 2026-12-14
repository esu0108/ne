#pragma once

// UI レイアウトのインスペクタ(ui_layout_document の右の列): 選んだ要素のフィールド(id・class・文字)、合う規則(勝つ順。nss_rule_view)、
// 計算した大きさ。直すと直し方を返す(.nui・.nss を書き換えるのは呼ぶ側。書き換えたら rebuild())。
//
// - フィールドは Enter か外を押すと決める(nui_field_edit)。.nui に書き間違いがある間は読むだけ
// - 規則の値を直す・宣言を足す・消す(nui_rule_edit)。live はドラッグの途中(呼ぶ側はプレビューにだけ効かせ、作り直さない)
// - 打っている間は作り直さない(invalidate() は打ち終わってから効く)
// - 翻訳のカード: "@キー" の文字の要素の、言語ごとの訳。行を押すと process_translations() がその言語とキーを返す(呼ぶ側が
//   ローカライズのタブで開く)
// - matched(): 選んだ要素に合う規則。画面を作り直さずに計算して覚える(つまみの書く先にも使う)

#include "field_commit.h"
#include "color_picker.h"
#include "nss_rule_view.h"
#include "shared_style_sheet.h"
#include "style_cascade.h"
#include "ui_preview.h"

#include "ne/editor/text_catalog.h"
#include "ne/ui/document.h"
#include "ne/ui/ui_root.h"
#include "ne/ui/interaction.h"
#include "ne/ui/text_field.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    struct nui_field_edit   // 要素の id・class(属性)か text(中身)
    {
        std::string what;
        std::string value;
    };

    struct nui_rule_edit
    {
        matched_rule target;
        nss_rule_edit edit;
    };

    struct nui_translation_pick   // 翻訳のカードの行を押した(language が空ならキーの行)
    {
        std::string key;
        std::string language;
    };

    class nui_inspector final : non_copyable
    {
    public:
        // parent の子に作る(縦に並べるスクロールの列)。見た目のスタイルシートは自分で足し、壊すときに外す
        nui_inspector( ui::document& doc, ui::interaction& input, ui::ui_root& root, const text_catalog& texts, ui::clipboard* clipboard,
                       ui::node parent, const ui_preview& preview );
        ~nui_inspector();
        nui_inspector( nui_inspector&& ) = delete;
        nui_inspector& operator=( nui_inspector&& ) = delete;

        static std::string_view style_text() noexcept;   // カード・フィールド(規則の見た目は nss_rule_view::style_text())

        void invalidate() noexcept;   // 選んだ要素・.nui・.nss が変わった(作り直しを待つ)
        void rebuild();               // すぐ作り直す
        void rebuild_keeping_focus();   // process_rules() の直しを書いた後: 直した規則のフィールドにフォーカスを戻す
        void update();                // 毎フレーム(プレビューを並べた後): 待っていて打っていなければ作り直す、計算した大きさ

        void process_picker() { m_picker.process(); }   // 毎フレーム、早く戻る前に(規則のフィールドが読む)
        std::optional<nui_field_edit> process_fields();
        std::optional<nui_rule_edit> process_rules();
        std::optional<nui_translation_pick> process_translations() const;
        void focus_field( std::string_view what );   // 全部を選ぶ(F2)

        const std::vector<matched_rule>& matched();
        bool typing() const;     // フィールドに打っている・規則のフィールドを直している
        bool dragging() const;   // 規則の数・色をドラッグしている

        // 調べる・テスト用
        ui::text_field* field( std::string_view what ) noexcept;   // "id"・"class"・"text"(無ければ nullptr)
        std::size_t rule_view_count() const noexcept { return m_rule_views.size(); }
        nss_rule_view& rule_view( std::size_t index ) noexcept { return *m_rule_views[ index ]; }
        const matched_rule& shown_rule( std::size_t index ) const noexcept { return m_shown[ index ]; }
        ui::node computed_text() const noexcept { return m_computed; }
        ui::node translation_row( std::string_view language ) const noexcept;   // 無ければ空(キーの行は "")

    private:
        struct field_entry
        {
            std::string what;
            std::unique_ptr<ui::text_field> field;
            std::string original;
            field_commit commit;   // Enter か外を押すと決める
        };

        void refresh_computed();
        std::vector<std::string> font_families() const;   // @font-face で名乗った系統

        ui::document& m_doc;
        ui::interaction& m_input;
        const text_catalog& m_texts;
        ui::clipboard* m_clipboard;
        color_picker m_picker;   // 規則の色を選ぶポップアップ(規則のフィールドを作り直しても開いたまま。毎フレーム process())
        const ui_preview& m_preview;
        shared_style_sheet m_sheet;
        shared_style_sheet m_rule_sheet;
        ui::node m_column;
        ui::node m_computed;
        std::vector<field_entry> m_fields;
        std::vector<std::unique_ptr<nss_rule_view>> m_rule_views;
        std::vector<matched_rule> m_shown;     // m_rule_views の規則(作ったときの)
        std::vector<matched_rule> m_matched;   // matched() が覚えたもの
        std::string m_translation_key;
        std::vector<std::pair<std::string, ui::node>> m_translation_rows;   // 言語(キーの行は "")と行
        bool m_dirty = true;
        bool m_matched_dirty = true;
        std::optional<std::pair<std::size_t, nss_rule_view::focus>> m_kept;   // 直した規則と、戻すフォーカス
    };
}
