#pragma once

// 足す機能を選ぶポップアップ(pipeline_outline の「＋」が開く)。ui::ui_root のポップアップのレイヤーに出す。
//
//   picker.open( { { "ne.bloom", true }, { "ne.motion_blur", false } }, "ポストプロセス", anchor );   // anchor の下(入らなければ上)
//   picker.process();   // root.begin_frame() の後
//   if( const auto type = picker.chosen() ) { ... }
//
// - 上に検索フィールド(開くとフォーカス)。打つと表示名・種類の名前・説明で絞る(英字は大文字と小文字を区別しない)
// - グループ(feature_group の順)ごとに見出しを付けて並べる。グループの中は渡した順
// - 行: グループの色のアイコン、表示名、一行の説明。使っている種類には「使用中」のマーク(選べる。2 つ目を足す)
// - ↑↓ で選び(端で回る)、Enter で決める。Esc・外を押すと閉じる。乗ると選び、押すと決める
// - 何も合わなければ「見つかりません」

#include "ne/editor/text_catalog.h"
#include "ne/ui/document.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/text_field.h"
#include "ne/ui/ui_root.h"

#include "feature_catalog.h"
#include "popup_placement.h"
#include "shared_style_sheet.h"

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    struct feature_choice
    {
        std::string type;
        bool used = false;   // パイプラインにもうある
    };

    struct picker_entry
    {
        feature_look look;
        bool used = false;
    };

    struct picker_section
    {
        feature_group group = feature_group::other;
        std::vector<picker_entry> entries;
    };

    // 絞ってグループに分ける(空のグループは出さない)
    std::vector<picker_section> arrange_features( std::span<const feature_choice> choices, std::string_view query, const text_catalog& texts );

    class feature_picker final : public ui::ui_popup, public ui::document_component, non_copyable
    {
    public:
        feature_picker( ui::ui_root& root, const text_catalog& texts, ui::clipboard* board = nullptr );
        ~feature_picker();
        feature_picker( feature_picker&& ) = delete;
        feature_picker& operator=( feature_picker&& ) = delete;

        // anchor(物理ピクセル。「＋」の四角)の左下から出す。phase は検索フィールドの空のときの文字に使う
        void open( std::vector<feature_choice> choices, std::string_view phase, const ui::rect& anchor );
        void close();
        bool is_open() const noexcept { return m_panel.valid(); }

        void process();
        std::optional<std::string> chosen() const { return m_chosen; }   // このフレームに選んだ種類

        // 調べる・テスト用
        static std::string_view style_text() noexcept;
        ui::text_field& search() noexcept { return *m_search; }
        ui::node panel() const noexcept { return m_panel; }
        std::span<const std::string> types() const noexcept { return m_types; }   // 出している行の種類(上から)
        ui::node row( std::size_t index ) const noexcept { return index < m_rows.size() ? m_rows[ index ] : ui::node{}; }
        int active() const noexcept { return m_active; }
        ui::document& doc() noexcept { return m_doc; }

        // ui_popup
        bool popup_open() const noexcept override { return is_open(); }
        void popup_dismiss() override { close(); }

    private:
        // document_component: 画面に入るよう置き、選んだ行が見えるようにずらす
        bool after_layout() override;

        void rebuild_list();
        void set_active( int index, bool reveal );
        void choose( int index );
        void handle_keys();

        ui::ui_root& m_root;
        ui::document& m_doc;
        const text_catalog& m_texts;
        ui::clipboard* m_board;
        shared_style_sheet m_sheet;
        shared_style_sheet m_group_sheet;
        std::vector<feature_choice> m_choices;
        ui::rect m_anchor;
        ui::node m_layer;
        ui::node m_panel;
        ui::node m_list;
        std::unique_ptr<ui::text_field> m_search;
        std::vector<ui::node> m_rows;
        std::vector<std::string> m_types;
        int m_active = -1;
        bool m_reveal = false;   // 次の after_layout() で選んだ行が見えるようにずらす
        popup_placement m_place;
        std::optional<std::string> m_chosen;
    };
}
