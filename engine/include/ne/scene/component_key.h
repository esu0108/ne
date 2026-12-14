#pragma once

// scene が持つコンポーネント(hierarchy、world_transform、prefab_part、prefab_attachment、file_id)を作る鍵。
// 書くのは scene の実装の中のエントリポイントだけ(engine/src/scene/component_access.h。決まりは ne/core/engine_component.h)

#include "ne/core/engine_component.h"

namespace ne::scene::detail
{
    struct scene_component_access;
    using engine_component_key = ne::engine_component_key<scene_component_access>;
}
