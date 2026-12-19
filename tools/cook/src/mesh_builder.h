#pragma once

#include "mesh_data.h"

#include "ne/asset/mesh_format.h"
#include "ne/cook/mesh_settings.h"

#include "ne/core/guid.h"
#include "ne/core/result.h"

#include <cstddef>
#include <vector>

namespace ne::cook
{
    struct mesh_build_options
    {
        bool optimize = true;   // 重複頂点の統合、頂点キャッシュ・オーバードロー・頂点フェッチの最適化
        u32 lod_count = 4;           // LOD の数(1 なら作らない)。減らせなくなったらそこで止める
        float lod_reduction = 0.5f;  // LOD ごとに三角形の数をこの割合にする
        lightmap_uv_mode lightmap_uv = lightmap_uv_mode::none;   // スキンのあるメッシュには作れない
        u32 lightmap_resolution = 256;   // automatic で UV を並べる解像度。source ではチャートの隙間がこの解像度で足りるものとする
    };

    // メッシュを最適化し、.nmesh ファイルの中身を作る
    result<std::vector<std::byte>> build_mesh_file( mesh_data mesh, guid id, const mesh_build_options& options );
}
