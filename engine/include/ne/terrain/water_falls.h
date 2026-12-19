#pragma once

// 浅水方程式の水から見つけた滝(gpu_shallow_water が GPU で滝の面を並べ、ここでまとめる)。
// 滝の面: 流れのある面で、両側の水面の差が大きい所(水が高い側から低い側へ落ちる)

#include "ne/core/types.h"
#include "ne/terrain/gpu_terrain.h"

#include <glm/vec2.hpp>

#include <span>
#include <vector>

namespace ne::terrain
{
    // 滝の見つけ方
    struct water_fall_settings
    {
        float min_drop = 1.5f;     // 面の両側の水面の差(m)がこれより大きく、
        float min_flow = 0.001f;   // 高い側から流れ出る流量(m²/s)がこれより大きい面(細い沢の滝も。見た目の濃さは waterfall::flow で変える)
        u32 interval = 15;         // 見つけ直す間隔(フレーム。0 なら見つけない)
        u32 capacity = 16384;      // 1 回に見つける面の上限
    };

    // 滝の面 1 つ(滝の上端のサンプル x, z から direction へ落ちる。0 = +x、1 = −x、2 = +z、3 = −z)
    struct water_fall_face
    {
        u32 x = 0;
        u32 z = 0;
        u32 direction = 0;
        float top = 0.0f;    // 滝の上端の水面
        float drop = 0.0f;   // 落ちた先の水面との差
        float flow = 0.0f;   // 上端の面の単位幅の流量(m²/s)
    };

    // 滝の面をまとめて滝にする: 流れの向きに続く面は 1 つの滝(落差は合計、run は (続いた面の数 − 1) × 間隔)、
    // 横に並ぶ同じ向き・同じ上端の列の滝は幅を足す(水面と単位幅の流量は平均、落差は大きいほう。流量は上端の面)。origin はサンプル (0, 0) のワールドの x, z
    std::vector<waterfall> merge_fall_faces( std::span<const water_fall_face> faces, glm::vec2 origin, float spacing );
}
