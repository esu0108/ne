// 地形の重ねて描くもの(terrain_overlay)をシェーダーの値(shader::terrain_overlay)にする。render_features.cpp・foliage_features.cpp が使う
#pragma once

#include "ne/terrain/gpu_terrain.h"

#include "interop/terrain.h"

#include <algorithm>

namespace ne::terrain::detail
{
    // 重ねて描くもの(terrain_overlay)のシェーダーの値(見せないものは濃さ 0)。ne.terrain・ne.terrain_grass と ne.foliage が使う
    inline void fill_overlay( shader::terrain_overlay& out, const terrain_overlay& in )
    {
        out = {};
        if( in.grid.visible && in.grid.cell_size > 0.0f )
        {
            out.grid_color = in.grid.color;
            out.grid_opacity = std::clamp( in.grid.opacity, 0.0f, 1.0f );
            out.grid_origin = in.grid.origin;
            out.grid_cell = in.grid.cell_size;
            out.grid_line_width = std::max( in.grid.line_width, 0.0f );
            out.grid_focus = in.grid.focus;
            out.grid_radius = std::max( in.grid.radius, 0.0f );
            out.grid_fade = std::clamp( in.grid.fade, 1e-3f, 1.0f );
            out.grid_min_cell_pixels = std::max( in.grid.min_cell_pixels, 0.0f );
        }
        for( const terrain_overlay::highlight& h : in.highlights )
        {
            if( !h.visible || out.highlight_count >= shader::terrain_max_highlights )
            {
                continue;
            }
            out.highlights[ out.highlight_count++ ] = { .color = h.color,
                                                        .fill = std::clamp( h.fill_opacity, 0.0f, 1.0f ),
                                                        .min = glm::min( h.min, h.max ),
                                                        .max = glm::max( h.min, h.max ),
                                                        .border = std::clamp( h.border_opacity, 0.0f, 1.0f ),
                                                        .width = std::max( h.border_width, 0.0f ),
                                                        .padding = {} };
        }
    }
}
