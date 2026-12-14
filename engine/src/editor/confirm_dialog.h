#pragma once

// 確認するダイアログ(エディタのツール): 題・文・ボタンを並べ、どれかを押すまでほかの UI を止める(モーダル)。
//
//   confirm_dialog dialog( text, root );
//   dialog.open( { .title = "…", .message = "…", .buttons = { "保存", "保存しない", "キャンセル" }, .accept = 0, .cancel = 2 } );
//   // 毎フレーム: root.begin_frame() → dialog.process() → … → dialog.end_frame() → root.end_frame() → dialog.paint()
//   if( auto chosen = dialog.chosen() ) { ... }   // 押したボタンの番号(押すと閉じる。set_error() で開いたまま文を足せる)
//
// - ui_root に一番手前のレイヤー(order 20)として足す。開いている間は画面全体を当たりにし(後ろを暗くする)、キーボードを取る
// - Enter は accept のボタン、Esc は cancel のボタン。← → / Tab でボタンを移り、Space で押す(interaction のキー操作)

#include "ne/core/types.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/style_sheet.h"
#include "ne/ui/ui_root.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "shared_style_sheet.h"

namespace ne::ui
{
    class draw_list;
    class font_library;
}

namespace ne::editor
{
    struct dialog_desc
    {
        std::string title;
        std::string message;
        std::vector<std::string> buttons;   // 右から左へ読むのでなく、書いた順に左から並べる
        u32 accept = 0;                     // Enter で押すボタン(目立たせる)
        u32 cancel = 0;                     // Esc で押すボタン
    };

    class confirm_dialog final : non_copyable
    {
    public:
        static constexpr int layer_order = 20;

        confirm_dialog( ui::text_system& text, ui::ui_root& root );
        ~confirm_dialog();
        confirm_dialog( confirm_dialog&& ) = delete;
        confirm_dialog& operator=( confirm_dialog&& ) = delete;

        void set_fonts( const ui::font_library& fonts );

        void open( dialog_desc desc );
        void close();
        bool is_open() const noexcept { return m_open; }
        void set_error( std::string_view message );   // 文の下に赤く出す(空なら消す)

        // ui_root::begin_frame() の後。押したボタンは chosen()(そのフレームだけ。押したら閉じる)
        void process();
        std::optional<u32> chosen() const noexcept { return m_chosen; }

        void end_frame( glm::vec2 viewport, float scale );
        void paint( ui::draw_list& list ) const;

        const ui::interaction& input() const noexcept { return m_input; }   // app::input_focus に渡す(カーソルの形)

        // 調べる・テスト用
        ui::document& doc() noexcept { return m_doc; }
        ui::node button( u32 index ) const noexcept { return index < m_buttons.size() ? m_buttons[ index ] : ui::node{}; }
        ui::ui_layer layer() const noexcept { return m_layer; }

    private:
        void choose( u32 index );

        ui::ui_root& m_root;
        ui::document m_doc;
        ui::interaction m_input;
        shared_style_sheet m_sheet;
        ui::ui_layer m_layer = ui::no_layer;
        ui::node m_backdrop;
        ui::node m_title;
        ui::node m_message;
        ui::node m_error;
        ui::node m_button_row;
        std::vector<ui::node> m_buttons;
        dialog_desc m_desc;
        bool m_open = false;
        std::optional<u32> m_chosen;
    };
}
