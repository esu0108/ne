#pragma once

// ui::title_bar: 自分で描くタイトルバー(platform::window_desc::custom_title_bar)の UI。
//
//   bar.begin_frame( input, dt );
//   switch( bar.action() ) { case title_bar_action::minimize: window.minimize(); break; ... }
//   bar.end_frame( viewport, scale, { .maximized = window.maximized(), .active = window.active() } );
//   window.set_title_bar_layout( bar.layout() );
//   bar.paint( draw_list );   // ほかの UI の後(一番手前)に描く
//
// - 帯は画面の上端に、題名、アプリがウィジェットを置ける場所(content()。タブやメニュー)、最小化・最大化(最大化中は元に戻す)・
//   閉じるのボタンを横に並べる。content() の直接の子はそれぞれ「UI として押せる所」として layout() に入る。
//   それ以外の空いた所は Windows のタイトルバー(ドラッグ、ダブルクリックで最大化、右クリックのメニュー)になる。
// - 中身は自分用の ui::document と ui::interaction(ゲームの UI とは別の木)。見た目は組み込みのスタイルシート
//   (style() で規則を足せる)。クラス: title-bar(.inactive / .maximized)、title-bar-text、title-bar-content、
//   title-bar-button、title-bar-minimize、title-bar-maximize、title-bar-close。ボタンのマークは帯の文字の色(color)で描く。
// - platform::window を直接は持たない(つなぐのはアプリ。Linux でもテストできるように)。
//
// スレッド: ゲームスレッドで使う。

#include "ne/core/types.h"
#include "ne/platform/input.h"
#include "ne/platform/title_bar.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/style_sheet.h"

#include <string>
#include <string_view>

namespace ne::ui
{
    struct title_bar_options
    {
        float height = 32.0f;   // 帯の高さ(論理ピクセル)
        std::string_view title;
        interaction_settings input = { .keyboard_navigation = false, .gamepad_navigation = false };
    };

    // このフレームに押されたボタン
    enum class title_bar_action : u8
    {
        none,
        minimize,
        toggle_maximize,
        close,
    };

    struct title_bar_state
    {
        bool maximized = false;   // 最大化している(最大化のボタンを「元に戻す」のマークにする)
        bool active = true;       // ウィンドウがアクティブ(false なら .inactive にして薄くする)
    };

    class title_bar final : non_copyable
    {
    public:
        explicit title_bar( text_system& text, const title_bar_options& options = {} );
        title_bar( title_bar&& ) = delete;
        title_bar& operator=( title_bar&& ) = delete;

        void set_fonts( const font_library& fonts ) { m_doc.set_fonts( fonts ); }   // 題の文字に使うフォントの系統(font_library)を決める
        // アプリのレイヤーのスタイルシート(組み込みの見た目の後に重なる。同じ詳しさならこちらが勝つ)。規則を足したら style_changed() を呼ぶ
        style_sheet& style() noexcept { return m_sheet; }
        void style_changed() noexcept { m_sheet.touch(); }
        void set_title( std::string_view title );

        // アプリがウィジェットを置く場所(題名の右からボタンの左まで)。直接の子の四角を「UI として押せる所」にする
        document& doc() noexcept { return m_doc; }
        const ui::interaction& input() const noexcept { return m_ui; }
        ui::interaction& input() noexcept { return m_ui; }   // content() に置くウィジェット(ui::menu_bar など)に渡す
        node content() const noexcept { return m_content; }
        node bar() const noexcept { return m_bar; }

        // 1 フレームを始める(入力を読む)
        void begin_frame( const platform::input_state& pointer, float delta_time );
        title_bar_action action() const noexcept { return m_action; }   // このフレームに押されたボタン(begin_frame() の後に読む)
        void end_frame( glm::vec2 viewport, float scale, const title_bar_state& state );
        void paint( draw_list& list ) const { m_doc.paint( list ); }

        // 当たり判定の領域(end_frame() の後。window::set_title_bar_layout() に渡す)
        const platform::title_bar_layout& layout() const noexcept { return m_layout; }
        // 帯の高さ(物理ピクセル。end_frame() の後)。ほかの UI はこの下に置く
        float height() const noexcept { return static_cast<float>( m_layout.height ); }

        bool wants_pointer() const noexcept { return m_ui.wants_pointer(); }
        bool capturing() const noexcept { return m_ui.capturing(); }
        platform::cursor_shape cursor() const noexcept { return m_ui.cursor(); }
        bool animating() const noexcept { return m_doc.animating() || m_ui.animating(); }

    private:
        enum class glyph : u8
        {
            minimize,
            maximize,
            close,
        };
        node add_button( std::string_view classes, glyph kind );
        void paint_glyph( draw_list& list, const canvas_context& context, glyph kind ) const;

        document m_doc;
        ui::interaction m_ui;
        style_sheet m_sheet;
        node m_bar;
        node m_title;
        node m_content;
        node m_minimize;
        node m_maximize;
        node m_close;
        std::string m_title_text;
        title_bar_state m_state;
        title_bar_action m_action = title_bar_action::none;
        float m_delta_time = 0.0f;
        platform::title_bar_layout m_layout;
    };
}
