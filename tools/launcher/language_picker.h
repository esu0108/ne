#pragma once

// ランチャーの新規作成で、ゲームが対応する言語を選ぶウィジェット。
//
// - ページ: 選んだ言語をチップで並べる(押すと外す)。最後に「＋ 言語を追加」。
// - 一覧: 「＋ 言語を追加」で、ui_root のポップアップのレイヤー(一番手前。右クリックのメニューと同じ)に開く。探すフィールドと、まだ選んでいない
//   言語(ne/core/language_catalog.h の表。押すと足す)。探すフィールドで Enter なら一番上を足す。外を押す・Esc・「＋ 言語を追加」を
//   もう一度押すと閉じる。開いている間のポインタとキーは一覧に行く(ui_root)。ボタンの下に、入らなければ上に出す。
// - 言語の名前は、それぞれの言語の字形で出す(document::set_language)。
//
// 要素は markup の template "language-picker"(ページ)・"language-popup"(一覧)・"language-chip"・"language-row" から作る。
// 一覧の "@キー" は popup_localizer がテキストにする(ポップアップのレイヤーの document のもの)。
// 1 フレームの順: ui_root::begin_frame() → ページの interaction::process() → process() → ページの document::update() → place()
//               → ui_root::end_frame()。

#include "ne/core/types.h"
#include "ne/editor/text_catalog.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/markup.h"
#include "ne/ui/text_field.h"
#include "ne/ui/ui_root.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace launcher
{
    class language_picker final : public ne::ui::ui_popup, ne::non_copyable
    {
    public:
        // container(ページ)の子にチップを作る。initial は表のタグ。search_placeholder は探すフィールドの薄い字
        language_picker( ne::ui::document& doc, ne::ui::interaction& input, ne::ui::ui_root& root, const ne::ui::markup& markup,
                         ne::ui::node container, ne::ui::document_localizer& popup_localizer, std::vector<std::string> initial,
                         std::string_view search_placeholder, ne::ui::clipboard* board );
        ~language_picker();

        void process();
        // 一覧を「＋ 言語を追加」の下(入らなければ上)に置く。ページの document::update() の後、ui_root::end_frame() の前。
        // viewport は物理ピクセル、scale は論理ピクセルに掛ける倍率
        void place( glm::vec2 viewport, float scale );
        void close();

        const std::vector<std::string>& languages() const noexcept { return m_languages; }   // 選んだ順
        bool changed() const noexcept { return m_changed; }   // このフレームに選んだものが変わった
        bool is_open() const noexcept { return m_popup.valid(); }
        void set_search_placeholder( std::string_view text );   // UI の言語を変えたとき

        // ui_popup
        bool popup_open() const noexcept override { return is_open(); }
        void popup_dismiss() override;

    private:
        void open();
        void add( std::string_view tag );
        void remove( std::size_t index );
        void rebuild_chips();
        void rebuild_rows();
        bool escape_pressed() const noexcept;

        struct item
        {
            std::string tag;
            ne::ui::markup_instance view;
            ne::ui::node root;
        };

        ne::ui::document& m_doc;           // ページ
        ne::ui::interaction& m_input;
        ne::ui::ui_root& m_root;
        ne::ui::document& m_popup_doc;     // ポップアップのレイヤー
        const ne::ui::markup& m_markup;
        ne::ui::document_localizer& m_popup_localizer;
        std::string m_placeholder;
        ne::ui::clipboard* m_board;   // 探すフィールドのコピー・貼り付け
        ne::ui::markup_instance m_view;
        ne::ui::node m_chips, m_add;
        ne::ui::markup_instance m_popup_view;   // 開いている間だけ
        ne::ui::node m_popup, m_list, m_none;
        std::unique_ptr<ne::ui::text_field> m_search;
        std::vector<std::string> m_languages;
        std::vector<item> m_chip_views;
        std::vector<item> m_rows;
        bool m_dismissed = false;   // このフレームに外を押して閉じた(同じ押し方で「＋ 言語を追加」を押していても開き直さない)
        bool m_changed = false;
    };
}
