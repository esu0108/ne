#pragma once

// ne::nav の実装だけが読む: ORCA(van den Berg ほか "Reciprocal n-Body Collision Avoidance")。XZ の平面の速度。
//
//   orca::workspace work;
//   const glm::vec2 v = orca::solve( agents[ i ], agents, neighbors, 1.5f, delta_time, work );
//
// - 相手とは time_horizon 秒ぶつからない速度のうち、preferred に一番近いもの(長さは max_speed まで)
// - 譲る割合は優先度の比(優先度の低いほうが多く譲る)。もう重なっていれば、このステップで離れる
// - すべてを満たせなければ、破る量の最大が一番小さい速度

#include "ne/core/types.h"

#include <glm/glm.hpp>

#include <span>
#include <vector>

namespace ne::nav::orca
{
    struct agent
    {
        glm::vec2 position = glm::vec2( 0.0f );
        glm::vec2 velocity = glm::vec2( 0.0f );    // 今の速度
        glm::vec2 preferred = glm::vec2( 0.0f );   // 進みたい速度
        float radius = 0.0f;
        float max_speed = 0.0f;
        float priority = 1.0f;                     // 0 より大きく
    };

    // 許される速度の半平面(direction の左側)
    struct line
    {
        glm::vec2 point = glm::vec2( 0.0f );
        glm::vec2 direction = glm::vec2( 0.0f );   // 長さ 1
    };

    // 解く間の作業場所(使い回す。スレッドごとに 1 つ)
    struct workspace
    {
        std::vector<line> lines;
        std::vector<line> projected;
    };

    // neighbors は all の番号(self を含まない)
    glm::vec2 solve( const agent& self, std::span<const agent> all, std::span<const u32> neighbors, float time_horizon, float delta_time,
                     workspace& work );
}
