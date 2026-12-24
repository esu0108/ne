#pragma once

// 確かめる窓: 題・文・ボタンを画面の真ん中に出し、どれかを押すまでほかの UI を操作させない(モーダル)。
//
//   ui::confirm_dialog confirm( doc, input );   // app::ui_screen なら screen->doc()、screen->input()
//   confirm.open( { .title = "設定を既定に戻しますか?", .message = "変えた設定は消えます。", .buttons = { "戻す", "やめる" }, .accept = 0, .cancel = 1 } );
//   confirm.process();                          // 毎フレーム、interaction::process() の後、document::update() の前に
//   if( confirm.chosen() == 0u ) { … }          // 押したボタンの番号(押したフレームだけ。押すと閉じる)
//
// - 開くと accept のボタンを選んだ状態にする(focus で変えられる。取り返しのつかない操作なら、やめる側を選んでおくとよい)。
//   ← → と Tab・十字キーで移り、Enter・Space・A で押す。Esc・B は cancel のボタンを押したことになる
// - 開いている間は、後ろを暗い幕が覆ってポインタを受け止め、フォーカスは窓の中だけを動く(interaction::set_focus_scope())。
//   閉じると、開く前に選んでいた要素に戻る
// - 重なり: ルートの子の中でツールチップの次に手前(z-index)。開いている窓の上に、別の confirm_dialog を開ける
// - 見た目は組み込みのスタイルシート(.ne-dialog-back.open > .ne-dialog > .ne-dialog-title、.ne-dialog-message、.ne-dialog-error.shown、
//   .ne-dialog-buttons > .ne-dialog-button(accept は .primary)> .ne-dialog-button-label)。アプリのスタイルシートで上書きできる
// - document と interaction はこれより長く生きること

#include "ne/core/types.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ne::ui
{
    struct confirm_dialog_desc
    {
        std::string title;                  // 空なら出さない
        std::string message;                // 改行できる。空なら出さない
        std::vector<std::string> buttons;   // 書いた順に左から並べる
        u32 accept = 0;                     // 目立たせるボタン
        u32 cancel = 0;                     // Esc・B で押すボタン
        std::optional<u32> focus;           // 開いたときに選んでおくボタン(無ければ accept)
    };

    class confirm_dialog final : non_copyable
    {
    public:
        confirm_dialog( document& doc, interaction& input );
        ~confirm_dialog();

        void open( const confirm_dialog_desc& desc );   // 開いていれば中身を替える
        void close();                                   // 何も選ばずに閉じる
        bool is_open() const noexcept { return m_open; }
        void set_error( std::string_view message );     // 文の下に赤く出す(空なら消す)。押された後に開き直して、できなかった理由を出すときなど

        void process();
        std::optional<u32> chosen() const noexcept { return m_chosen; }

        node box() const noexcept { return m_back; }    // 後ろを覆う幕(窓はその子)
        node button( u32 index ) const noexcept { return index < m_buttons.size() ? m_buttons[ index ] : node{}; }

    private:
        std::optional<u32> pressed_button();
        void show_text( node text, std::string_view content );

        document& m_doc;
        interaction& m_input;
        node m_back;
        node m_title;
        node m_message;
        node m_error;
        node m_button_row;
        std::vector<node> m_buttons;
        u32 m_accept = 0;
        u32 m_cancel = 0;
        bool m_open = false;
        std::optional<u32> m_chosen;
        // 閉じたら戻すもの
        node m_previous_scope;
        node m_previous_focus;
        bool m_previous_focus_visible = false;
    };
}
