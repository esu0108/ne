#pragma once

// シーンの光のコンポーネント(scene::directional_light、scene::ambient_light、scene::point_light、scene::spot_light)から、
// 描画の光(render::directional_light、render::local_light の配列)を作る。環境マップとライトプローブはモジュール
// (app::environment_module、app::light_probe_module)が渡す。
// scene は描画を知らないので、変換はここに置く。app::run() が update() の後に毎フレーム呼ぶ。
//
// 今の描画が使う平行光源は1つ。2 つ以上あれば最初の1つ(エンティティの並びの順)を使う。
// 光のエンティティが無ければ render::directional_light の既定の値。

#include "ne/render/local_lights.h"
#include "ne/render/render_feature.h"

#include <entt/entity/registry.hpp>

#include <cstddef>
#include <vector>

namespace ne::app
{
    struct scene_lighting
    {
        render::directional_light light;
        std::size_t directional_lights = 0;   // シーンの平行光源の数(2 つ以上なら、使わないものがある)
        std::vector<render::local_light> local_lights;   // 点光源とスポットライト(エンティティの並びの順)
    };

    scene_lighting lighting_from( const entt::registry& registry );
    // out を作り直す(local_lights の領域を使い回す)
    void lighting_from( const entt::registry& registry, scene_lighting& out );
}
