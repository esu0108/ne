#pragma once

// トランジションとキーフレームで動かす値(src/ui だけが読む)。
// 項目と置き場所の対応は style_sheet.h の項目の表(NE_UI_LAYOUT_PROPERTIES・NE_UI_VISUAL_PROPERTIES)をそのまま使う。
// 動かせる項目を増やすときは is_animatable() に足す(新しい型の値なら、下の並びと mix() にも)。.nss の transition に書ける名前は、
// 宣言の表と is_animatable() から決まる

#include "ne/ui/style_sheet.h"

#include <optional>
#include <variant>
#include <vector>

namespace ne::ui
{
    using animated_value = std::variant<float, glm::vec2, color, std::optional<color>, length, offset_length, offset_2d, corner_radii, transform_style,
                                        backdrop_style, std::vector<shadow_style>>;

    animated_value read_value( const layout_style& layout, const visual_style& visual, style_property p );
    void write_value( layout_style& layout, visual_style& visual, style_property p, const animated_value& value );   // value は同じ項目から読んだもの
    animated_value mix( const animated_value& from, const animated_value& to, float t );   // 間の値(どちらも同じ項目から読んだもの)

    // ピクセルと割合の和だけで決まる長さか(間の値を作れる)。auto・中身の大きさ・下限や上限の付いたものは違う
    bool interpolable( const length& l ) noexcept;
}
