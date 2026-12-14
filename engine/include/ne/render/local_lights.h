#pragma once

// 点光源とスポットライト(render_view::parameters に入れる型)。ne.light_clusters がクラスタに分け、ne.lighting が使う。
// app::run() がシーンの scene::point_light / scene::spot_light から作って入れる(app::lighting_from())。

#include "ne/core/types.h"

#include "ne/interop/light_clusters.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <span>

namespace ne::render
{
    struct local_light
    {
        glm::vec3 position = glm::vec3( 0.0f );                  // 光源の位置(ワールド)
        float range = 10.0f;                                     // 光の届く距離(メートル。ここで光が 0 になる)
        glm::vec3 intensity = glm::vec3( 1.0f );                 // 光度(線形 RGB。距離 d での照度 = intensity / d²)
        glm::vec3 direction = glm::vec3( 0.0f, 0.0f, -1.0f );   // スポットライトの光が進む向き(ワールド)
        float inner_angle = 0.0f;                                // スポットの角度(半角、ラジアン)。outer_angle が 0 なら点光源
        float outer_angle = 0.0f;                                // スポットライトの外側の角(半角、ラジアン。ここで光が 0 になる)
        bool cast_shadows = false;                               // 影を落とす(ne.local_shadows が描く)
        u32 shadow_key = 0;                                      // 影を使い回す鍵(フレームをまたいで同じ光に同じ値。app はエンティティ)

        bool spot() const noexcept { return outer_angle > 0.0f; }
    };

    // 描き終わるまで、指す先を書き換えない。
    // GPU の光の番号(ne.light_clusters のバッファの光、ne.local_shadows の光の項目)は、gpu_lights() の並びの番号。
    // 光を GPU に並べる機能は、どれも gpu_lights() を使う(番号がずれない)
    struct local_lights
    {
        std::span<const local_light> lights;

        // GPU に送る光(先頭から shader::max_local_lights 個まで。超えた分は使わない)
        std::span<const local_light> gpu_lights() const noexcept
        {
            return lights.first( std::min<std::size_t>( lights.size(), shader::max_local_lights ) );
        }
        bool truncated() const noexcept { return lights.size() > shader::max_local_lights; }
    };
}
