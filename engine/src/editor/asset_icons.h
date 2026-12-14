#pragma once

// アセットの種類のアイコン(アセットのパネルの行・セルと、インスペクタのアセットのフィールドが使う)。
// 名前の表は 0 がフォルダ、最後が表に無い種類。行・セルは表のアイコンを全部作っておき、1 つだけ見せる

#include <array>
#include <cstddef>
#include <string_view>

namespace ne::editor
{
    inline constexpr std::array<std::string_view, 9> asset_icon_names{ "folder", "layers", "cube", "image", "bone", "film", "font", "volume", "file" };
    inline constexpr std::size_t folder_icon_index = 0;

    std::size_t asset_icon_index( std::string_view asset_type ) noexcept;   // asset_icon_names の番号(フォルダは folder_icon_index)
    inline std::string_view asset_icon( std::string_view asset_type ) noexcept { return asset_icon_names[ asset_icon_index( asset_type ) ]; }
}
