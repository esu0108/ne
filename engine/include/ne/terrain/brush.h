#pragma once

// 地形を編集するブラシ(盛る・掘る・平らにする・ならす)と、範囲を決まった高さにする操作(建物の敷地など)。
// どれも height_field::modify() で書き換えるので、変わったタイルが記録され、描画と LOD の木に届く。
//
//     terrain::apply_brush( field, { .center = hit.position, .radius = 40.0f, .mode = terrain::brush_mode::raise }, delta_time );
//     terrain::level_area( field, { 100.0f, 200.0f }, { 132.0f, 224.0f }, 35.0f, 6.0f );   // 敷地を 35 m に、周り 6 m でなじませる

#include "ne/core/math.h"
#include "ne/terrain/height_field.h"

#include <functional>

namespace ne::terrain
{
    enum class brush_mode : u8
    {
        raise,     // 盛る(strength メートル / 秒)
        lower,     // 掘る(strength メートル / 秒)
        flatten,   // target_height に近づける(strength は 1 秒あたりに近づく割合。1 以上ならすぐ)
        smooth,    // 周りの平均に近づける(strength は 1 秒あたりの割合)
    };

    struct brush
    {
        glm::vec3 center = glm::vec3( 0.0f );   // ワールド(x, z を使う)
        float radius = 20.0f;                   // メートル
        float falloff = 0.5f;                   // 縁から内側へ、強さを 0 から 1 へ滑らかに上げる幅(半径に対する割合。0〜1)
        float strength = 10.0f;
        brush_mode mode = brush_mode::raise;
        float target_height = 0.0f;             // flatten の高さ
        // ワールドの x, z の強さに掛ける値(0〜1。0 の所は変えない。建物の敷地などを守る)。空なら掛けない
        std::function<float( glm::vec2 world_xz )> mask;
    };

    // 中心からの距離 distance の重み(0〜1)
    float brush_weight( const brush& b, float distance ) noexcept;

    // ブラシを delta_time 秒ぶん当てる。書き換えた範囲(サンプル)を返す
    sample_rect apply_brush( height_field& field, const brush& b, float delta_time );

    // ワールドの長方形 [min, max](x, z)を height にし、外側 blend メートルで元の高さへ滑らかにつなぐ。書き換えた範囲を返す
    sample_rect level_area( height_field& field, glm::vec2 min, glm::vec2 max, float height, float blend );
}
