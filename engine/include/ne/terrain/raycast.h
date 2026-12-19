#pragma once

// 地形へのレイキャスト(マウスで地形を指す、物を地面に置くなど)。描くときと同じ三角形(セルごとに 2 つ。LOD 0 の形)に当てる。
// lod_tree の高さの最小・最大で、当たらないノードを飛ばし、近いノードから順に調べる(タイルの中はセルを順にたどる)。
//
//     if( auto hit = terrain::raycast( field, tree, origin, direction ) ) { place( hit->position ); }
//
// tree は field と同じ大きさで、field の変更を反映していること(app::terrain_module::tree() が反映したものを返す)

#include "ne/core/math.h"
#include "ne/terrain/height_field.h"
#include "ne/terrain/lod_tree.h"

#include <limits>
#include <optional>

namespace ne::terrain
{
    struct terrain_hit
    {
        glm::vec3 position = glm::vec3( 0.0f );
        glm::vec3 normal = glm::vec3( 0.0f, 1.0f, 0.0f );   // 当たった三角形の上向きの法線
        float distance = 0.0f;                               // origin からの距離(direction の長さの単位)
        u32 cell_x = 0;                                      // 当たったセル
        u32 cell_z = 0;
    };

    // origin から direction(長さ 1 でなくてよい。distance はその倍数)の向きへ max_distance まで。下から当たる面も数える
    std::optional<terrain_hit> raycast( const height_field& field, const lod_tree& tree, const glm::vec3& origin, const glm::vec3& direction,
                                        float max_distance = std::numeric_limits<float>::max() );
}
