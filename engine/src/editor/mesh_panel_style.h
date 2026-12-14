#pragma once

// モデルのタブの右の列(mesh_info_panel・mesh_settings_panel)の見た目。どちらのパネルも同じ名前で登録する(shared_style_sheet。1 つだけ)

#include "foldable_section.h"

#include <string_view>

namespace ne::editor
{
    inline constexpr std::string_view mesh_panel_style = R"nss(
.mesh-heading { height: 24px; padding: 6px 0 2px; gap: 4px; font-size: 11px; color: $text-faint; white-space: nowrap; cursor: pointer; }
.mesh-heading:hover { color: $text-label; }
.mesh-chevron { width: 10px; height: 10px; }
.mesh-section { gap: 1px; padding-bottom: 4px; }
.mesh-row { min-height: 20px; gap: 6px; }
.mesh-label { width: 130px; flex-shrink: 0; font-size: 12px; color: $text-label; white-space: nowrap; overflow: hidden; }
.mesh-value { font-size: 12px; color: $text-body; white-space: nowrap; overflow: hidden; }
.mesh-sub { padding-left: 12px; }
.mesh-item { min-height: 20px; padding: 0 4px; gap: 6px; border-radius: 3px; color: $text-body; cursor: pointer; }
.mesh-fold { width: 14px; height: 18px; flex-shrink: 0; justify-content: center; border-radius: 3px; cursor: pointer; color: $text-faint; }
.mesh-fold:hover { background: $hover; color: $text-label; }
.mesh-fold.mesh-fold-none { cursor: default; }
.mesh-fold.mesh-fold-none:hover { background: transparent; }
.mesh-fold-icon { width: 9px; height: 9px; }
.mesh-item-text { font-size: 12px; white-space: nowrap; overflow: hidden; }
.mesh-item:hover { background: $hover; }
.mesh-item.mesh-selected { background: $accent-33; color: $accent-text; }
.mesh-item.mesh-off { color: $text-faint; cursor: default; }
.mesh-item.mesh-off:hover { background: transparent; }
.mesh-morph-name { font-size: 12px; color: $text-label; white-space: nowrap; overflow: hidden; }
.mesh-morph-count { width: 44px; font-size: 11px; color: $text-faint; white-space: nowrap; }
.mesh-morph-field { width: 70px; }
.mesh-button { height: 22px; padding: 0 8px; border-radius: 4px; justify-content: center; cursor: pointer; color: $text-body; background: $hover-soft; font-size: 12px; white-space: nowrap; }
.mesh-button:enabled:hover { background: $hover; }
.mesh-apply { margin-top: 6px; }
.mesh-button:disabled { color: $text-off; cursor: default; }
.mesh-note { font-size: 11px; color: $text-faint; padding: 2px 0; }
.mesh-hidden { display: none; }
)nss";

    // 段の見出し(foldable_section)
    inline constexpr foldable_section_style mesh_section_style{
        .heading_class = "mesh-heading", .icon_class = "mesh-chevron", .body_class = "mesh-section", .hidden_class = "mesh-hidden" };
}
