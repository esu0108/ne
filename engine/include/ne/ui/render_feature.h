#pragma once

// UI を描く描画機能(ne.ui)と、そのパラメータ。render は UI を知らない: UI の側が描画機能を作り、登録する。
//
//   registry.add( ui::feature );                                    // "ne.ui" を登録する(app::register_standard_features() も登録する)
//   view.parameters.set( ui::ui_overlay{ &list } );                 // 画面に重ねる UI
//   view.parameters.set( ui::world_ui_panels{ frame.panels() } );   // 3D 空間に置く UI の板(ne/ui/world_ui.h)
//
// ne.ui は after_output のフェーズに置く(描き方は engine/src/ui/ui_feature.cpp の先頭)。HDR10 のときはスロット ui_overlay
// (render/slots.h)に描き、compose のフェーズの ne.compose がシーンと合わせる。

#include "ne/core/types.h"

#include <glm/glm.hpp>

#include <span>

namespace ne::render
{
    struct feature_type;
}

namespace ne::ui
{
    class draw_list;

    // 画面に重ねる UI(描き終わるまで書き換えない)。render_view::parameters に入れる
    struct ui_overlay
    {
        const draw_list* list = nullptr;
    };

    // 3D 空間に置く UI の板の、物の陰の扱い
    enum class world_ui_depth : u8
    {
        test,     // 物の陰は描かない
        fade,     // 物の陰は occluded_opacity を掛けて薄く描く(名札など)
        always,   // 深度を比べない(いつも手前)
    };

    // 3D 空間に置く UI の板1枚(ne.ui が、画面の UI より前に、遠い板から順に描く)。
    // list の座標(ピクセル。左上が原点、右・下が正)を world でワールドへ移した平面に描く。色は画面の UI と同じく
    // トーンマッピングの後の sRGB の値のまま重ねる(露出・ブルームで変わらない)。深度は書かない
    struct world_ui_panel
    {
        const draw_list* list = nullptr;       // 描画の命令(描き終わるまで書き換えない)
        glm::mat4 world = glm::mat4( 1.0f );   // list の座標からワールドへの変換(z = 0 の平面に置く)
        glm::vec2 size = glm::vec2( 0.0f );    // list の座標での板の大きさ(視錐台の外の判定、並べる順、滑らかにする幅に使う)
        world_ui_depth depth = world_ui_depth::test;
        float occluded_opacity = 0.3f;         // fade のときの、物の陰の不透明度
    };

    // 3D 空間に置く UI の板(描き終わるまで書き換えない)。render_view::parameters に入れる
    struct world_ui_panels
    {
        std::span<const world_ui_panel> panels;
    };

    // UI の描画機能の種類("ne.ui")。feature_registry::add() で登録する
    extern const render::feature_type feature;
}
