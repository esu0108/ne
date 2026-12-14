#pragma once

// シーンから NavMesh の入力を集める(エディタの「NavMesh を焼く」が使う)。
//
// - 歩く面: 動かない物(physics::collider だけで rigid_body が無い。センサーは除く)の形。ボックス・球・カプセルは三角形にし、
//   メッシュ(physics::mesh_shape)は変換済みの .nmesh を assets から読む(assets が無いか、読めなければ warnings に足して飛ばす)。
//   トランスフォームはワールド(親をたどる)。形のスケールは物理と同じ(ボックスは軸ごと、球とカプセルは xyz の最大)
// - 描画だけの物(当たり判定の無いメッシュ)は使わない(歩けない飾りを含めない)
// - nav_modifier のボックスは volumes に、nav_link は links に(collect_links())

#include "ne/nav/nav_builder.h"

#include <entt/entity/registry.hpp>

#include <string>
#include <vector>

namespace ne::asset
{
    class asset_database;
}

namespace ne::nav
{
    build_input collect_build_input( const entt::registry& registry, const asset::asset_database* assets = nullptr, std::vector<std::string>* warnings = nullptr );

    // シーンの nav_link(ワールド。終点のエンティティが無い・消えていれば end_offset)
    std::vector<off_mesh_link> collect_links( const entt::registry& registry );
}
