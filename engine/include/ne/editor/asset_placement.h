#pragma once

// シーンにアセットを置く(アセットのパネル・ヒエラルキー・インスペクタが共有する)。
//
//   if( editor::is_placeable( entry ) ) { auto placed = editor::place_asset( registry, components, *entry ); }
//
// - 置けるもの(placeable_types の順): プレハブ(scene)と、メッシュ(mesh = モデル)
// - プレハブはインスタンスのルート(scene::place_prefab)、メッシュは名前・transform・mesh_renderer のエンティティ
//   (マテリアルのフィールドは空: メッシュの既定のマテリアル)。どちらも名前はファイルの名前(拡張子を除く)
// - 読み込みの関数(type_registry::asset_loader<scene_document>() / <gpu_mesh>())が無ければ置けない

#include "ne/asset/asset_database.h"
#include "ne/asset/mesh_format.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/scene_file.h"

#include <entt/entity/registry.hpp>

#include <array>
#include <optional>
#include <string_view>
#include <vector>

namespace ne::editor
{
    inline constexpr std::array<std::string_view, 2> placeable_types = { scene::scene_document::asset_type, asset::mesh_format::asset_type };

    bool is_placeable( const asset::asset_entry* entry ) noexcept;   // シーンに置けるアセット(null は置けない)

    // database の置けるもの(placeable_types の順、その中はインデックスの順)
    std::vector<const asset::asset_entry*> placeable_assets( const asset::asset_database& database );

    // 置いたもの(ルート)。置けない種類・読み込みの関数が無ければ無し
    std::optional<entt::entity> place_asset( entt::registry& registry, const scene::component_registry& components, const asset::asset_entry& entry );
}
