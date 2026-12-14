#include "asset_icons.h"

#include "ne/asset/mesh_format.h"
#include "ne/scene/scene_file.h"

#include <algorithm>

namespace ne::editor
{
    std::size_t asset_icon_index( std::string_view asset_type ) noexcept
    {
        // asset_icon_names の 1 番から同じ並び
        constexpr std::array<std::string_view, asset_icon_names.size() - 2> types{
            scene::scene_document::asset_type, asset::mesh_format::asset_type, "texture", "skeleton", "animation", "font", "sound" };
        const auto it = std::ranges::find( types, asset_type );
        return it != types.end() ? static_cast<std::size_t>( it - types.begin() ) + 1 : asset_icon_names.size() - 1;
    }
}
