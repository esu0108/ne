#pragma once

#include "mesh_data.h"

#include "ne/core/result.h"

namespace ne::cook
{
    // ライトマップの UV を xatlas で作る(mesh.lightmap_uvs を置き換える)。チャートの境目では頂点を分けるので、
    // 頂点の並び(位置・属性・スキン・ブレンドシェイプ)とインデックスも作り直す。三角形の並びは変わらない。
    // UV は 1 辺 resolution テクセルくらいのアトラスに隙間を空けて並べ、[0, 1] にする。実際に並べた解像度を返す
    result<u32> unwrap_lightmap_uvs( mesh_data& mesh, u32 resolution );
}
