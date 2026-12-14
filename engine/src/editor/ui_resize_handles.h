#pragma once

// UI レイアウトのプレビューで、選んだ要素の枠のつまみを引いて大きさ・位置・余白を変える(ui_layout_document が使う)。
// ここは当たり判定と、引いた量から値を出すところだけ(状態は持たない。1 回の引っぱりは ui_resize_session)。
//
//   if( const auto edge = ui_resize_handles::hit( frame, pointer, grip, absolute ) ) { start = { .edge = *edge, … }; }
//   for( const resize_value& v : ui_resize_handles::values( start, pointer, snap ) ) { … }   // 引いている間、毎フレーム
//
// - 並ぶ要素: 右の辺(幅)・下の辺(高さ)・右下の角(両方)。位置は並びで決まるので左・上は無い
// - position: absolute の要素: 4 つの辺と 4 つの角。左・上を引くと位置(left・top)と大きさを一緒に変える
//   (right・bottom を基準に置いた要素は、その側を変える)。枠の中を引くと動かす(move)
// - Alt で padding、Ctrl で margin(引いた辺。動かすときは使わない)。Shift で 8px ごと。大きさと余白は 0 より小さくしない

#include "ne/core/types.h"
#include "ne/platform/input.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/style.h"

#include <glm/glm.hpp>

#include <optional>
#include <string_view>
#include <vector>

namespace ne::editor
{
    enum class resize_edge : u8
    {
        right,
        bottom,
        corner,   // 右下
        left,
        top,
        top_left,
        top_right,
        bottom_left,
        move,     // 枠の中(position: absolute の要素だけ)
    };

    struct resize_sides
    {
        bool left = false;
        bool top = false;
        bool right = false;
        bool bottom = false;
    };
    resize_sides sides_of( resize_edge edge ) noexcept;   // move はどれも false

    enum class resize_part : u8
    {
        size,      // width・height(と位置)
        padding,   // Alt
        margin,    // Ctrl
    };

    struct resize_start
    {
        resize_edge edge = resize_edge::corner;
        resize_part part = resize_part::size;
        glm::vec2 pointer = glm::vec2( 0.0f );   // 押した所(エディタの物理ピクセル)
        float pixels_per_unit = 1.0f;            // 論理ピクセル 1 つがエディタの何ピクセルか(プレビューの縮み × UI の倍率)
        glm::vec2 size = glm::vec2( 0.0f );      // 今の値(論理ピクセル): 幅・高さ
        ui::edges padding;
        ui::edges margin;
        bool absolute = false;                   // position: absolute
        ui::edges inset;                         // left・top・right・bottom(absolute のとき)
        bool inset_right = false;                // right を基準に置いている
        bool inset_bottom = false;
    };

    struct resize_value
    {
        std::string_view property;   // "width"・"left"・"padding-right" など
        float value = 0.0f;          // 論理ピクセル(整数)
    };

    class ui_resize_handles final
    {
    public:
        static constexpr float snap_step = 8.0f;

        // frame(選んだ要素の枠。エディタの物理ピクセル)のつまみの上か(grip はつまみの半分の幅)。
        // absolute なら 4 つの辺と角、枠の中は move
        static std::optional<resize_edge> hit( const ui::rect& frame, glm::vec2 point, float grip, bool absolute ) noexcept;
        static platform::cursor_shape cursor( resize_edge edge ) noexcept;
        static resize_part part_of( bool alt, bool control ) noexcept { return control ? resize_part::margin : alt ? resize_part::padding : resize_part::size; }
        // 変える項目(書く先を決めるのに使う。values() と同じ並び)
        static std::vector<std::string_view> properties( const resize_start& start );

        static std::vector<resize_value> values( const resize_start& start, glm::vec2 pointer, bool snap );

        ui_resize_handles() = delete;
    };
}
