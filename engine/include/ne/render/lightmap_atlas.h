#pragma once

// ライトマップのアトラス: 静的なメッシュのインスタンスごとに、ライトマップの正方形の領域をページ(page_size × page_size の
// テクスチャ)に割り当てる。メッシュのライトマップの UV([0, 1]。mesh_format::chunk_lightmap_uvs)をページの UV にするには
//
//     page_uv = uv * scale_offset.xy + scale_offset.zw
//
// 領域の 1 辺は、表面積とテクセル密度(1 m あたりのテクセル数)から決める(4 の倍数。BC 圧縮のブロックを他と共有しない)。

#include "ne/core/types.h"

#include <glm/vec4.hpp>

#include <span>
#include <vector>

namespace ne::render
{
    struct lightmap_atlas_settings
    {
        float texels_per_meter = 10.0f;
        u32 page_size = 1024;   // ページ(テクスチャ)の一辺(テクセル。4 の倍数)
        u32 min_size = 8;       // 小さい物でも取る領域の一辺(テクセル。4 の倍数)
    };

    // 割り当てるインスタンス
    struct lightmap_request
    {
        float surface_area = 0.0f;   // インスタンスの表面積(ワールド空間、m²)
        float scale = 1.0f;          // テクセル密度に掛ける(scene::mesh_renderer::lightmap_scale)
    };

    struct lightmap_placement
    {
        u32 page = 0;
        u32 x = 0;
        u32 y = 0;
        u32 size = 0;   // 領域の一辺(テクセル)
        glm::vec4 scale_offset = glm::vec4( 1.0f, 1.0f, 0.0f, 0.0f );
    };

    struct lightmap_atlas
    {
        u32 page_count = 0;
        std::vector<lightmap_placement> placements;   // 配置(lightmap_request を頼んだ順)
    };

    // 領域の 1 辺(テクセル。min_size から page_size まで)
    u32 lightmap_size( const lightmap_request& request, const lightmap_atlas_settings& settings ) noexcept;

    // 大きい順に、ページの下から詰める(スカイライン)。入らなくなったら次のページ
    lightmap_atlas pack_lightmaps( std::span<const lightmap_request> requests, const lightmap_atlas_settings& settings );
}
