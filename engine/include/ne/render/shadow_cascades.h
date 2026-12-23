#pragma once

// 平行光源のカスケードシャドウ(CSM)の計算(CPU 側。GPU に依存しない)。
//
// - 分割: カメラの近平面から影の距離までを、対数と線形の混合(λ)で分ける。
// - 各カスケードは、視錐台の区間を囲む境界球で決める(カメラが回転しても大きさが変わらない)。
// - 光源の正射影は reversed-Z(光源に近いほど深度 1)。
// - テクセル単位のスナップ: ワールドの原点がシャドウマップのテクセルの格子に乗るように射影をずらす
//   (カメラが動いても影の縁が揺れない)。
// - カメラの射影は ne::math::perspective_reversed_z(対称な透視投影)を前提にし、行列から近平面と画角を読む。

#include "ne/core/math.h"
#include "ne/core/types.h"

#include "ne/interop/shadow_cascades.h"

#include <array>

namespace ne::render
{
    inline constexpr u32 max_shadow_cascades = shader::max_shadow_cascades;

    struct shadow_settings
    {
        u32 cascade_count = 4;          // カスケードの数(1〜4)
        u32 resolution = 2048;          // 1 カスケードのシャドウマップの一辺(テクセル)
        float distance = 100.0f;        // 影を落とす最大の距離(カメラの前方向、メートル)
        float split_lambda = 0.75f;     // 分割のしかた(0 で線形、1 で対数。間は混ぜる)
        float blend_ratio = 0.1f;       // カスケードの境目で次のカスケードと混ぜる幅(区間の長さに対する割合)
        float normal_offset = 1.5f;     // 影を読む位置を法線の向きにずらす量(テクセル単位)
        i32 depth_bias = -4;            // ラスタライザーの深度バイアス(reversed-Z なので負)
        float slope_scaled_depth_bias = -2.0f;
    };

    struct shadow_cascade
    {
        glm::mat4 view_projection = glm::mat4( 1.0f );   // ワールド → シャドウマップのクリップ空間の行列
        float split_near = 0.0f;   // このカスケードの近い側の距離(カメラの前方向、メートル)
        float split_far = 0.0f;
        float radius = 0.0f;       // このカスケードが覆う境界球の半径(メートル)
        float texel_size = 0.0f;   // 1 テクセルのワールドでの大きさ(メートル)
        // 影を受ける所(カメラに見えていて、このカスケードを読む区間。混ぜる幅と、影を読むときのずれの分だけ広げる)に影が届かない物を
        // 捨てる面。球がどれかの面の外(dot( n, 中心 ) + w < −半径)なら、光の進む向きへ動かしても入らない。使わない面は (0, 0, 0, 1)
        std::array<glm::vec4, 6> receivers = { glm::vec4( 0, 0, 0, 1 ), glm::vec4( 0, 0, 0, 1 ), glm::vec4( 0, 0, 0, 1 ),
                                               glm::vec4( 0, 0, 0, 1 ), glm::vec4( 0, 0, 0, 1 ), glm::vec4( 0, 0, 0, 1 ) };
    };

    struct shadow_cascade_set
    {
        std::array<shadow_cascade, max_shadow_cascades> cascades = {};
        u32 count = 0;
    };

    // view / projection はカメラのもの。light_direction は光が進む向き
    shadow_cascade_set compute_shadow_cascades( const glm::mat4& view, const glm::mat4& projection,
                                                const glm::vec3& light_direction, const shadow_settings& settings );

    // GPU に渡す形(スロット shadow_cascades のバッファ。並びは ne/interop/shadow_cascades.h)
    shader::shadow_cascades to_gpu( const shadow_cascade_set& set, const shadow_settings& settings );
}
