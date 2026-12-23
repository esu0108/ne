#pragma once

// 草の輪(ne.terrain_grass): カメラの周りの輪ごとの、葉の種類・数・幅を決める。
// 輪 k は株の間隔 spacing × 2^k、範囲 [ radius × 2^( k − 1 ), radius × 2^k )(k = 0 は真ん中から)。外の輪ほど葉の形を簡単にして数を増やし、
// 描く葉の量(葉の面積 ÷ 地面の面積)をゆっくり減らす(決まりは shaders/interop/terrain.h の terrain_grass_ring_*)。
// カメラの位置に依らない(格子の置き方は terrain_grass_feature.cpp)。確かめ方: tools/scripts/grass_coverage.py

#include "ne/core/types.h"
#include "ne/terrain/gpu_terrain.h"

#include <vector>

namespace ne::terrain
{
    struct grass_ring
    {
        u32 leaf_kind = 0;         // shader::terrain_grass_leaf_*
        u32 segments = 1;          // 葉 1 枚の節の数(葉の束は 1)
        u32 blades = 1;            // 株 1 つの葉(または葉の束)の数
        float spacing = 0.0f;      // 株の間隔(メートル)
        float width = 0.0f;        // 葉(または葉の束)の幅(メートル)
        float inner_radius = 0.0f; // 受け持つ距離(inner 以上 outer 未満)
        float outer_radius = 0.0f;
        float keep_end = 1.0f;     // 輪の外の端で残す株の割合(次の輪の葉の量へなだらかにつなぐ。一番外は 1)
        float clump_scale = 1.0f;  // 株の葉を散らす範囲の倍率(間隔と同じ割合)
    };

    // 葉 1 枚(または葉の束 1 つ)が覆う面積 ÷( 幅 × 長さ )。葉の束は、切り抜いた後に残る葉の面積
    [[nodiscard]] float grass_leaf_shape( u32 leaf_kind, u32 segments );

    // 輪 k の葉の量(葉の面積 ÷ 地面の面積。一番内側の輪を 1 とした割合)
    [[nodiscard]] float grass_ring_amount( u32 k );

    [[nodiscard]] std::vector<grass_ring> make_grass_rings( const grass_look& look );
}
