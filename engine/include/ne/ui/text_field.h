#pragma once

// ui::text_field: 文字の入力フィールド(ui::document の要素の上に作るウィジェット)。
//
// - 枠の要素(フォーカスでき、乗るとカーソルが I の形)と、その中に文字の要素と、空のときに薄く出すプレースホルダーの要素を作る。はみ出したら枠の中をスクロールする
//   (1 行なら横、複数行なら縦。キャレットが見える位置へずらす)。
// - キャレット、選択、変換中の文字列の下線は、document::paint() が木を描いた後に重ねて描く(document_component。選択は文字の
//   上に半透明で重なる)。キャレットが見えるようにずらすのも document::update() が並べた後に行う。
// - 入力: 文字(IME で確定した文字列を含む)、← → ↑ ↓ Home End(Shift で選択、Ctrl で単語・全体)、Backspace / Delete
//   (Ctrl で単語)、Enter(複数行なら改行、1 行なら submitted())、Ctrl+A / C / X / V / Z / Y(Ctrl+Shift+Z もやり直し)。
//   ポインタ: 押した位置へキャレット、ドラッグで選択、Shift を押しながらで選択を広げる、ダブルクリックで単語を選ぶ。
// - IME: 変換中の文字列はキャレットの位置に下線付きで仮に表示し、確定したら本文に入れる。候補ウィンドウの位置は caret_rect() を
//   window::set_text_input() に渡す。
// - 見た目: 枠は .ne-text-field(空の間は .empty も付く)、文字は .ne-text-field-text、プレースホルダーは .ne-text-field-placeholder。
//   文字の色・大きさは枠か先祖に書けば受け継ぐ。キャレットは caret-color(無ければ文字の色)、選択範囲は selection-color で変える。
//   text_field_options の *_color・caret などに書いた色は、スタイルより強い。
//     .form { color: #202020; selection-color: #4c8dff66; }
//     .form .ne-text-field-placeholder { color: #00000060; }
//
// 1 フレームの順: interaction::process() → process() → document::update() → document::paint()。
// document と interaction は text_field より長く生かす(作ると document に自分を登録し、消すと外す。入力は interaction から読む)
// 位置はすべて UTF-8 のバイト(文字の境目)。

#include "ne/core/types.h"
#include "ne/platform/input.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ne::ui
{
    // クリップボード(テストでは偽物を渡す。ゲームは OS のもの: app::system_clipboard)
    class clipboard
    {
    public:
        virtual ~clipboard() = default;
        virtual std::string text() = 0;
        virtual void set_text( std::string_view utf8 ) = 0;
    };

    struct text_field_options
    {
        bool multiline = false;
        u32 max_length = 0;                 // 文字の数の上限(0 なら無し)
        std::string placeholder;            // 空のときに薄く出す文字
        // 大きさ・行の高さなど(wrap は multiline のときだけ使う)。既定のままの項目は先祖から受け継ぐ。色は text_color に書く
        // (text.style.fill は、スタイルにも先祖にも色が無いときだけ使う)
        text_content text;
        std::optional<color> text_color;          // 文字の色(無ければスタイルの color)
        std::optional<color> placeholder_color;   // プレースホルダーの色(無ければスタイルの .ne-text-field-placeholder)
        std::optional<color> caret;               // キャレットの色(無ければスタイルの caret-color、それも無ければ文字の色)
        std::optional<color> selection;           // 選択範囲の色(無ければスタイルの selection-color、それも無ければ半透明の紫)
        std::optional<color> composition;         // 変換中の文字列の下線の色(無ければ文字の色を少し薄くしたもの)
        float caret_width = 1.5f;           // キャレットの太さ(論理ピクセル)
        float blink_interval = 0.53f;       // キャレットの点滅の間隔(秒。0 なら点滅しない)
        clipboard* board = nullptr;         // コピー・貼り付け(nullptr ならしない。text_field より長く生かす)
    };

    class text_field final : public document_component, non_copyable
    {
    public:
        // box / look は枠の要素のスタイル(大きさ・余白・背景など)。focusable などは text_field が足す
        text_field( document& doc, interaction& input, node parent, const text_field_options& options = {}, const layout_style& box_style = {},
                    const visual_style& look = {} );
        ~text_field();

        node box() const noexcept { return m_box; }
        node text_node() const noexcept { return m_text_node; }

        bool enabled() const noexcept;
        void set_enabled( bool on );   // 使えるかを変える(止めている間は打てない。変換中の文字列は本文に確定する)

        const std::string& text() const noexcept { return m_text; }
        void set_text( std::string_view content );   // 文字を替える(キャレットは終わりへ。元に戻す履歴は消す)
        void set_placeholder( std::string_view placeholder );   // 空のときに薄く出す文字を替える(UI の言語を変えたとき)

        u32 caret() const noexcept { return m_caret; }
        u32 anchor() const noexcept { return m_anchor; }   // 選択の、キャレットと反対の端(バイト)
        bool has_selection() const noexcept { return m_caret != m_anchor; }
        std::string_view selected_text() const noexcept;
        void select( u32 anchor_index, u32 caret_index );
        void select_all();

        bool focused() const noexcept { return m_focused; }
        bool composing() const noexcept { return m_composition.active(); }
        // このフレームに、変換中のままフォーカスが外れたので、変換中の文字列を本文に確定した。
        // IME にはまだ変換中の文字列が残っているので、呼ぶ側は window::cancel_composition() で消す
        // (消さないと、次にフォーカスを得たフィールドに同じ文字列が入る。document_component として document にも答える)
        bool committed_composition() const noexcept override { return m_committed_composition; }
        bool changed() const noexcept { return m_changed; }       // このフレームで文字が変わった
        bool submitted() const noexcept { return m_submitted; }   // このフレームで Enter を押した(1 行のとき)

        // 入力を処理する(interaction::process() の後、document::update() の前。入力と経過時間は interaction から読む)
        void process();
        // キャレットの四角(物理ピクセル。document::update() の後)。IME の候補ウィンドウの位置に使う
        rect caret_rect() const noexcept { return m_caret_rect; }
        // document_component: フォーカスがある間はキャレットの四角(IME の候補ウィンドウの位置)
        std::optional<rect> text_input_area() const noexcept override
        {
            return m_focused ? std::optional<rect>( m_caret_rect ) : std::nullopt;
        }

    private:
        // document_component: 並べた後にキャレットが見えるようにスクロールし、キャレットの位置を求める。描いた後に選択・
        // 変換中の下線・キャレットを重ねる
        bool after_layout() override;
        void paint_overlay( draw_list& list ) const override;

        enum class edit_kind : u8
        {
            none,
            typing,
            deleting,
        };

        struct snapshot
        {
            std::string text;
            u32 caret = 0;
            u32 anchor = 0;
        };

        void handle_key( const platform::text_event& e );
        // process() の段
        void follow_focus();
        void handle_pointer();
        void select_word_at( u32 position );
        // handle_key() の段
        void move_horizontally( const platform::text_event& e );
        void move_to_line_edge( const platform::text_event& e, const text_layout* layout );
        void move_vertically( const platform::text_event& e, const text_layout* layout );
        void erase_at_caret( const platform::text_event& e );
        void handle_shortcut( const platform::text_event& e );
        void insert( std::string_view content, edit_kind kind = edit_kind::typing );
        void erase( u32 begin, u32 end, edit_kind kind );
        void remember( edit_kind kind );
        void restore( std::vector<snapshot>& from, std::vector<snapshot>& to );
        void move_to( u32 position, bool extend );
        u32 selection_begin() const noexcept { return std::min( m_caret, m_anchor ); }
        u32 selection_end() const noexcept { return std::max( m_caret, m_anchor ); }
        u32 position_at( glm::vec2 point ) const noexcept;   // 画面の点 → 本文の位置
        u32 to_display( u32 position ) const noexcept;       // 本文の位置 → 表示している文字列の位置(変換中の文字列の分ずれる)
        void refresh_display();
        void restart_blink() noexcept { m_blink_start = m_time; }

        document& m_doc;
        interaction& m_input;
        text_field_options m_options;
        node m_box;
        node m_text_node;
        node m_placeholder;

        std::string m_text;
        u32 m_caret = 0;
        u32 m_anchor = 0;
        float m_preferred_x = -1.0f;   // ↑ ↓ で動くときの x(負なら今のキャレットから)
        platform::ime_composition m_composition;

        std::vector<snapshot> m_undo;
        std::vector<snapshot> m_redo;
        edit_kind m_last_edit = edit_kind::none;

        bool m_focused = false;
        bool m_committed_composition = false;
        bool m_ignore_composition = false;   // フォーカスを得たときに、ほかのフィールドの変換が残っていた(消えるまで使わない)
        bool m_changed = false;
        bool m_submitted = false;
        bool m_selecting = false;   // ポインタでドラッグして選んでいる
        bool m_reveal = false;      // after_layout() でキャレットが見えるようにずらす
        float m_time = 0.0f;
        float m_blink_start = 0.0f;
        rect m_caret_rect;
    };
}
