#pragma once

// エディタの UI の土台(editor_app.cpp が持つ): 設定・テキスト・フォント・文字・外枠(editor_shell)・閉じる前の確認・
// クリップボードと、描くリスト。
//
// 1 フレーム:
//   ui.update_fonts();
//   ui.begin_frame( frame );       // 外枠と確認が入力を受ける(パネルより先)
//   …パネル…
//   ui.order_input( frame );       // 入力の順(確認 → メニュー → タイトルバー → 外枠)を決める
//   …シーン・コマンド…
//   ui.finish_frame( frame, window );   // 並べて描く(外枠 → メニューとタイトルバー → 確認)
//
// - 壊れる順: 確認 → 外枠 → 文字 → フォント(UI はフォントを参照する)

#include "ne/app/application.h"
#include "ne/editor/editor_fonts.h"
#include "ne/editor/editor_texts.h"
#include "ne/editor/user_settings.h"
#include "ne/ui/text_field.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/text.h"

#include "confirm_dialog.h"
#include "editor_shell.h"

#include <glm/glm.hpp>

#include <array>

namespace ne::platform
{
    class window;
}

namespace ne::editor
{
    // エディタのテキストを、設定の言語(空なら OS の UI の言語)で
    const text_catalog& prepare_texts( text_catalog& texts, const user_settings& settings );

    class editor_ui final : non_copyable
    {
    public:
        editor_ui( job::scheduler& jobs, user_settings initial );

        user_settings& settings() noexcept { return m_settings; }
        const text_catalog& texts() const noexcept { return m_texts; }
        editor_shell& shell() noexcept { return m_shell; }
        const editor_shell& shell() const noexcept { return m_shell; }
        confirm_dialog& dialog() noexcept { return m_dialog; }
        const confirm_dialog& dialog() const noexcept { return m_dialog; }
        ui::clipboard& clipboard() noexcept { return m_clipboard; }

        float scale( const platform::window& window ) const;   // UI の大きさ(DPI × 設定)
        static glm::vec2 viewport( const platform::window& window );   // ウィンドウの中身(論理でない画素。0 にしない)

        void update_fonts() { m_fonts.update(); }
        void begin_frame( const app::frame_context& frame );
        void order_input( app::frame_context& frame );
        // 並べて描き、frame.packet に渡す。画面の UI の中身が変わったときだけ描き直す(frame.packet.changed)
        void finish_frame( app::frame_context& frame, platform::window& window );

    private:
        // OS のクリップボード(入力フィールド)
        class system_clipboard final : public ui::clipboard
        {
        public:
            std::string text() override;
            void set_text( std::string_view utf8 ) override;
        };

        user_settings m_settings;   // ランチャーの「設定」(UI の言語と大きさ。開いたときに読む)
        text_catalog m_texts;       // テキスト(ne/editor/editor_texts.h。設定の言語)
        editor_fonts m_fonts;
        ui::text_system m_text;
        editor_shell m_shell;       // 外枠(タイトルバー・ドッキング・ステータスバー。ui_root を持つので確認より先に作る)
        confirm_dialog m_dialog;    // 閉じる前の確認(m_shell の ui_root の一番手前のレイヤー)
        system_clipboard m_clipboard;
        std::array<ui::draw_list, app::frame_packet_count> m_lists;
        u64 m_ui_hash = 0;   // 前のフレームの画面の UI の中身
    };
}
