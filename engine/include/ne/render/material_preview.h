#pragma once

// マテリアルの確認(ne.material_preview。エディタのマテリアルのタブ)のビューの入力。
//
//   render::material_preview preview{ .material = gpu_material_of( value, bindings ), .group_flags = material_group_flags( value ),
//                                     .textures = loaded };
//   view.parameters.set( std::move( preview ) );
//
// - 原点の半径 1 の球を描く。カメラはビューのもの(球の外に置く)
// - 光は light_direction から(影なし)と環境光(environment_lighting があれば IBL、無ければ render_view::light の半球の色)
// - textures は描き終えるまでテクスチャを生かしておくためのもの(material のバインドレス番号のテクスチャを入れる)

#include "ne/render/gpu_texture.h"

#include "ne/interop/material.h"

#include <glm/glm.hpp>

#include <vector>

namespace ne::render
{
    struct material_preview
    {
        shader::material material = {};   // 描くマテリアル(GPU の形。gpu_material_of() で作る)
        u32 group_flags = 0;              // material_group_flags()(両面・アルファで抜く)
        glm::vec3 light_direction = glm::normalize( glm::vec3( -0.5f, -0.6f, -0.6f ) );   // 光が進む向き(ワールド空間)
        glm::vec3 light_illuminance = glm::vec3( 8.0f );                                  // 照度(線形 RGB。directional_light の既定と同じ)
        std::vector<texture_asset> textures;
    };
}
