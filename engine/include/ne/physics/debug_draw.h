#pragma once

// 物理の当たり判定をデバッグ描画で見る(scene::debug_draw)。コンポーネントから描くので、physics_world が無くてもよい

#include "ne/scene/debug_draw.h"

namespace ne::physics
{
    struct collider_colors
    {
        glm::vec4 static_body = scene::debug_color::gray;
        glm::vec4 kinematic = scene::debug_color::blue;
        glm::vec4 dynamic = scene::debug_color::green;
        glm::vec4 character = scene::debug_color::yellow;
        glm::vec4 sensor = scene::debug_color::cyan;
    };

    // collider(ボックス・球・カプセル。メッシュの形は描かない)と character_controller のカプセルを、transform のワールドのトランスフォームで描く
    // (形に掛けるスケールは physics_world と同じ: ボックスは軸ごと、球は xyz の最大値、カプセルは scaled_capsule())
    void draw_colliders( const entt::registry& registry, scene::debug_draw& debug, const collider_colors& colors = {},
                         bool depth_test = true );
}
