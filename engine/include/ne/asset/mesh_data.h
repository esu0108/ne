#pragma once

// 実行中に頂点と三角形から作るメッシュの形と、.nmesh の中身への変換。
//
//   asset::mesh_data data;
//   const u32 stone = data.add_slot( "stone", stone_material_guid );
//   data.positions.push_back( { 0.0f, 0.0f, 0.0f } ); ...                    // 頂点と、スロットごとの三角形(反時計回りが表)
//   data.slots[ stone ].indices.insert( data.slots[ stone ].indices.end(), { 0, 1, 2 } );
//   const guid id = guid::generate();
//   render::mesh_asset mesh = rt.meshes().create( id, "wall", asset::write_mesh( data, id ) );
//
// LOD・スキン・ブレンドシェイプ・ライトマップの UV は持たない。元ファイルのあるモデルは ne_cook が変換する。

#include "ne/asset/mesh_format.h"
#include "ne/core/guid.h"
#include "ne/core/types.h"

#include <glm/glm.hpp>

#include <cstddef>
#include <string>
#include <vector>

namespace ne::asset
{
    struct mesh_data
    {
        // マテリアルのスロットと、それで描く三角形
        struct slot
        {
            std::string name;
            guid material;              // 既定のマテリアル(.nmat)の GUID(無効なら既定のマテリアル)
            std::vector<u32> indices;   // 三角形の頂点の番号(3 つずつ)
        };

        std::vector<glm::vec3> positions;
        std::vector<mesh_format::vertex_attributes> attributes;   // positions と同じ並び
        std::vector<slot> slots;

        // スロットを足し、番号を返す
        u32 add_slot( std::string name, const guid& material );
        bool empty() const noexcept;   // 三角形が無い
    };

    // .nmesh の中身にする(mesh_assets::create() に渡す)。三角形の無いスロットはサブメッシュにしない。data は空でないこと
    std::vector<std::byte> write_mesh( const mesh_data& data, const guid& id );
}
