#pragma once

// 色を選ぶポップアップ(エディタの色のフィールドすべてが使う: インスペクタ・マテリアルの色のフィールド、.nss の規則の色の宣言)。
// ui::ui_root のポップアップのレイヤーに出す。
//
//   if( input.clicked( swatch ) ) picker.toggle( linear_rgba, { .alpha = true, .title = "color", .names = 変数 }, doc, swatch );
//                                                    // 色見本の下(入らなければ上)に開く。同じ色見本でもう一度押すと閉じる
//   picker.process();   // root.begin_frame() の後、毎フレーム(閉じていても呼ぶ)
//   if( const auto next = picker.changed() ) { … picker.dragging() なら途中 }   // このフレームに人が変えた色(線形)
//   if( picker.drag_ended() ) { 途中の値を決める }
//   if( const auto& name = picker.chosen_name() ) { … }   // 名前付きの色を押した(changed() もその色)
//
// - 上から: 見出し(title)、彩度・明度の四角(横が彩度、縦が明度)、色相の帯、不透明度の帯(alpha のときだけ)、
//   色見本と 16 進のフィールド(#RRGGBB か #RRGGBBAA。sRGB)、R G B (A) の数のフィールド(線形 0〜1)、名前付きの色(names。押すと名前ごと選ぶ)
// - 四角と帯は押した所の値になり、押したままドラッグで続けて変わる。数のフィールドのドラッグも途中(dragging())
// - 値は線形の色で受け渡す。四角・帯・16 進は sRGB で見せる(見た目どおりに選べる)。灰色・黒にしても色相は覚えておく
// - 閉じる: Esc・外を押す(数のフィールドに打っている間の Esc は、そのフィールドの打ち込みをやめる)・toggle() で同じ色見本をもう一度
//   (開いた色見本を押すと、押したときに外として閉じる。離したクリックの toggle() では開き直さない)

#include "ne/editor/text_catalog.h"
#include "ne/ui/document.h"
#include "ne/ui/text_field.h"
#include "ne/ui/ui_root.h"
#include "ne/ui/widgets.h"

#include "popup_placement.h"
#include "shared_style_sheet.h"

#include <glm/glm.hpp>

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    // 色の変換(どれも 0〜1)
    glm::vec3 hsv_to_rgb( glm::vec3 hsv ) noexcept;
    glm::vec3 rgb_to_hsv( glm::vec3 rgb ) noexcept;            // 灰色の色相は 0
    glm::vec4 linear_to_srgb( glm::vec4 linear ) noexcept;     // 不透明度はそのまま。0〜1 に収める
    glm::vec4 srgb_to_linear( glm::vec4 srgb ) noexcept;
    ui::color to_ui_color( glm::vec4 linear ) noexcept;        // UI の色(sRGB の 8bit)
    glm::vec4 from_ui_color( ui::color c ) noexcept;           // 線形に(to_ui_color と行き来して同じ値に戻る)
    std::string color_hex( glm::vec4 linear, bool alpha );     // "#RRGGBB" か "#RRGGBBAA"(sRGB)
    std::optional<glm::vec4> parse_color_hex( std::string_view text );   // # は省いてよい。6 桁(不透明)か 8 桁。線形にして返す

    struct named_color
    {
        std::string name;   // 押すと chosen_name() に出す($accent など)
        glm::vec4 linear = glm::vec4( 1.0f );
    };

    struct color_picker_options
    {
        bool alpha = true;               // 不透明度の帯とフィールド
        std::string title;               // 見出し(空なら出さない)
        std::vector<named_color> names;  // 名前付きの色の一覧(空なら出さない)
    };

    class color_picker final : public ui::ui_popup, public ui::document_component, non_copyable
    {
    public:
        color_picker( ui::ui_root& root, const text_catalog& texts, ui::clipboard* board = nullptr );
        ~color_picker();
        color_picker( color_picker&& ) = delete;
        color_picker& operator=( color_picker&& ) = delete;

        // anchor_doc の anchor(色見本)の下に出す。anchor は並べ直すたびに追う(作り直した直後でもよい)
        void open( glm::vec4 linear, color_picker_options options, const ui::document& anchor_doc, ui::node anchor );
        // 色見本を押した: その色見本で開いていれば(押したときに閉じていれば)閉じたまま、ほかは開く
        void toggle( glm::vec4 linear, color_picker_options options, const ui::document& anchor_doc, ui::node anchor );
        void close();
        bool is_open() const noexcept { return m_panel.valid(); }
        // 色見本を作り直した(開いたまま新しい色見本を追う)・その色見本に付いて開いているか
        void set_anchor( const ui::document& anchor_doc, ui::node anchor ) noexcept
        {
            m_anchor_doc = &anchor_doc;
            m_anchor = anchor;
        }
        bool anchored_to( const ui::document& anchor_doc, ui::node anchor ) const noexcept
        {
            return is_open() && m_anchor_doc == &anchor_doc && m_anchor == anchor;
        }

        void process();
        std::optional<glm::vec4> changed() const noexcept { return m_changed; }
        const std::optional<std::string>& chosen_name() const noexcept { return m_chosen_name; }
        void set_value( glm::vec4 linear );   // 外で変わった(元に戻した)。ドラッグの間は替えず、打ち込み中のフィールドの文字も替えない
        glm::vec4 value() const noexcept { return m_value; }
        bool dragging() const noexcept;       // 四角・帯・数のフィールドをドラッグしている
        bool drag_ended() const noexcept { return m_drag_ended; }   // このフレームにドラッグを離した
        bool typing() const noexcept;

        // 調べる・テスト用
        ui::document& doc() noexcept { return m_doc; }
        ui::node panel() const noexcept { return m_panel; }
        ui::node plane() const noexcept { return m_plane; }
        ui::node hue_bar() const noexcept { return m_hue; }
        ui::node alpha_bar() const noexcept { return m_alpha_bar; }
        ui::text_field* hex_field() noexcept { return m_hex.get(); }
        ui::number_field* channel( std::size_t index ) noexcept { return index < m_channels.size() ? m_channels[ index ].get() : nullptr; }
        ui::node name_chip( std::size_t index ) const noexcept { return index < m_name_chips.size() ? m_name_chips[ index ] : ui::node{}; }
        glm::vec3 hsv() const noexcept { return m_hsv; }

        // ui_popup
        bool popup_open() const noexcept override { return is_open(); }
        void popup_dismiss() override;

    private:
        enum class part : u8
        {
            none,
            plane,
            hue,
            alpha,
        };

        bool after_layout() override;   // 色見本の下に置く

        ui::node area_of( part p ) const noexcept;
        void press_areas();                       // 四角・帯を押した・押している
        void drag( part target, glm::vec2 cursor );
        void read_hex();                          // 16 進のフィールドを決めた
        void read_channels();
        void read_names();
        void set_from_hsv();                      // m_hsv と不透明度から値を求める
        void take_value( glm::vec4 linear );      // 値から m_hsv を求め直す(灰色・黒なら色相・彩度を残す)
        void show();                              // マーク・帯の色・フィールドを今の値に
        void close_on_escape();

        ui::ui_root& m_root;
        ui::document& m_doc;
        const text_catalog& m_texts;
        ui::clipboard* m_board;
        shared_style_sheet m_sheet;
        const ui::document* m_anchor_doc = nullptr;
        ui::node m_anchor;
        ui::rect m_anchor_rect;   // 最後に見た色見本の四角(色見本が消えたらこれを使う)
        popup_placement m_place;
        color_picker_options m_options;
        glm::vec4 m_value = glm::vec4( 1.0f );   // 線形
        glm::vec3 m_hsv = glm::vec3( 0.0f, 0.0f, 1.0f );
        part m_held = part::none;
        bool m_was_dragging = false;
        bool m_drag_ended = false;
        bool m_dismissed = false;   // 外を押して閉じ、まだ離していない(離したフレームまで。toggle() が見る)
        std::optional<glm::vec4> m_changed;
        std::optional<std::string> m_chosen_name;

        ui::node m_layer;
        ui::node m_panel;
        ui::node m_plane;
        ui::node m_plane_marker;
        ui::node m_hue;
        ui::node m_hue_marker;
        ui::node m_alpha_bar;
        ui::node m_alpha_fill;
        ui::node m_alpha_marker;
        ui::node m_swatch;
        std::unique_ptr<ui::text_field> m_hex;
        std::array<std::unique_ptr<ui::number_field>, 4> m_channels;
        std::vector<ui::node> m_name_chips;
    };
}
