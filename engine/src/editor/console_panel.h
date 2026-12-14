#pragma once

// コンソールのパネル(editor_app.cpp が持つ): エディタが集めたログ(log_buffer)の一覧。外枠(editor_shell)の document の、
// コンソールのパネルの中身に作る。
//
// - 上のフィールド: 情報・警告・エラーの切り替え(数を出す。押すと出す・隠す)、検索のフィールド(本文に含むもの。英字は大文字と小文字を区別しない)、
//   「再生で消す」、見えている行のコピー、クリア
// - 行: 種類のアイコン・時刻・本文の 1 行目・まとめた数(×3)。見えている行だけを要素にする(ui::virtual_list)。一番下を見ている間は
//   新しい行に合わせてスクロールする。古い行が捨てられても見ている所は保つ
// - クリックで選ぶと、下のフィールドに全文を出す。パネルを最後に押していれば Ctrl+C で選んだ行をコピーする
// - document はこれより長く生きること

#include "ne/core/log.h"
#include "editor_frame.h"
#include "shared_style_sheet.h"
#include "ne/core/types.h"
#include "ne/editor/text_catalog.h"
#include "ne/platform/input.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/text_field.h"
#include "ne/ui/virtual_list.h"

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace ne::editor
{
    class log_buffer;
    struct log_entry;

    struct console_context
    {
        ui::document& doc;
        ui::interaction& input;
        ui::node content;            // パネルの中身の要素
        const text_catalog& texts;
        log_buffer& log;
        ui::clipboard* clipboard = nullptr;   // コピーと、検索のフィールドの貼り付け
    };

    class console_panel final : non_copyable
    {
    public:
        explicit console_panel( const console_context& context );
        ~console_panel();
        console_panel( console_panel&& ) = delete;
        console_panel& operator=( console_panel&& ) = delete;

        // 1 フレーム: 外枠の begin_frame() の後、document::update() の前。raw はウィンドウの入力そのまま(パネルを最後に押したかを見る)、
        // input は外枠のレイヤーの入力。log の update() もここで呼ぶ
        void process( const editor_frame& frame );

        bool typing() const noexcept;               // 検索のフィールドに打っている
        bool clear_on_play() const noexcept { return m_clear_on_play; }
        // その種類だけを出し、検索を空にして一番下へ(ステータスバーの数を押した)
        void show_only( log_level level );

        // 調べる用
        std::span<const u64> visible() const noexcept { return m_visible; }   // 出している行(通し番号)
        std::optional<u64> selected() const noexcept { return m_selected; }
        bool shown( log_level level ) const noexcept { return m_show[ slot( level ) ]; }
        bool active() const noexcept { return m_active; }
        std::string visible_text() const;   // コピーのボタンがコピーする文字
        ui::virtual_list& list() noexcept { return *m_list; }
        ui::text_field& search() noexcept { return *m_search; }
        ui::node chip( log_level level ) const noexcept { return m_chips[ slot( level ) ].box; }
        ui::node play_toggle() const noexcept { return m_play_toggle; }
        ui::node copy_button() const noexcept { return m_copy; }
        ui::node clear_button() const noexcept { return m_clear; }
        ui::node detail() const noexcept { return m_detail; }
        ui::node detail_text() const noexcept { return m_detail_text; }

        static std::string line_of( const log_entry& entry );   // 「12:34:56 [warning] 本文 (×3)」

    private:
        struct chip_nodes
        {
            ui::node box;
            ui::node count;
            u64 shown_count = ~u64( 0 );
        };
        static std::size_t slot( log_level level ) noexcept;

        bool matches( const log_entry& entry ) const;
        void apply_changes();
        void refilter();
        void bind( ui::node item, u32 index );
        void select( std::optional<u64> serial );
        void refresh_serial( u64 serial );
        void update_chips();
        void handle_events();
        void handle_keys( const platform::input_state& input );
        void copy( const std::string& text );

        ui::document& m_doc;
        ui::interaction& m_input;
        const text_catalog& m_texts;
        log_buffer& m_log;
        ui::clipboard* m_clipboard;
        shared_style_sheet m_sheet;
        ui::node m_content;
        std::array<chip_nodes, 3> m_chips;
        ui::node m_play_toggle;
        ui::node m_copy;
        ui::node m_clear;
        ui::node m_scroll;
        ui::node m_empty;
        ui::node m_detail;
        ui::node m_detail_text;
        std::unique_ptr<ui::text_field> m_search;
        std::unique_ptr<ui::virtual_list> m_list;

        std::array<bool, 3> m_show{ true, true, true };
        std::string m_query;               // 検索の文字(小文字にしたもの)
        std::vector<u64> m_visible;        // 出している行の通し番号(小さい順)
        std::optional<u64> m_selected;
        bool m_clear_on_play = false;
        bool m_active = false;
    };
}
