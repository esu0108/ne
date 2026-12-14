#pragma once

// ui::icons: 線で描くアイコン(組み込み)。24×24 の格子に、太さ 2 の線(端とつなぎ目は丸い)で描く細い線のアイコン。
// 画像もフォントも使わず draw_list の線と円で描くので、どの大きさ・倍率でもにじまない。
//
//   .nui:  <box class="button"><icon name="play" class="icon"/><text class="button-label">@card.run</text></box>
//   C++:   doc.create_icon( parent, "play" );
//   .nss:  .icon { width: 16px; height: 16px; }   大きさは要素の大きさ(内側の正方形に合わせる)。色は文字の色(color。先祖から受け継ぐ)
//
// 形は小さな経路の書き方で持つ(icons.cpp の表): M x y(始点)、L x y(直線)、Q cx cy x y(2次曲線)、Z(始点へ閉じる)、
// O cx cy r(円)。アイコンを足すのは表に 1 行。

#include "ne/core/types.h"
#include "ne/ui/document.h"
#include "ne/ui/draw_list.h"

#include <span>
#include <string_view>
#include <vector>

namespace ne::ui
{
    // 読んだ形(格子の座標)
    struct icon_shape
    {
        struct segment
        {
            enum class kind : u8
            {
                line,        // 直線(points[ 0 ] → points[ 1 ])
                quadratic,   // points[ 0 ] → points[ 2 ](制御点 points[ 1 ])
                circle,      // 中心 points[ 0 ]、半径 points[ 1 ].x
            };
            kind type = kind::line;
            glm::vec2 points[ 3 ] = {};
        };
        std::vector<segment> segments;
    };

    inline constexpr float icon_grid = 24.0f;         // アイコンの格子の大きさ(24 × 24)
    inline constexpr float icon_stroke_width = 2.0f;  // 格子での線の太さ

    std::span<const std::string_view> icon_names() noexcept;          // 組み込みのアイコンの名前の一覧
    const icon_shape* find_icon( std::string_view name ) noexcept;      // 名前のアイコンを探す(無ければ nullptr)

    // 経路の書き方を読む(書き間違いは、読めた所まで)
    icon_shape parse_icon_path( std::string_view path );

    // box(物理ピクセル)の内側の正方形(中央)に描く
    void paint_icon( draw_list& list, const icon_shape& icon, const rect& box, color stroke );

    // canvas の要素の描く関数(document::create_icon() が使う)。知らない名前はログに出し、何も描かない
    canvas_painter icon_painter( std::string_view name );
}
