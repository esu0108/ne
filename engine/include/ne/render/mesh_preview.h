#pragma once

// メッシュの確認(ne.mesh_preview。エディタのメッシュのタブ)のビューの入力。
//
//   render::mesh_preview preview{ .mesh = meshes.load( id ), .lod = 0, .mode = mesh_preview_mode::normals };
//   view.parameters.set( std::move( preview ) );
//
// - メッシュをメッシュ空間のまま(原点に)描く。カメラはビューのもの。読み込み中・失敗したメッシュは描かない(背景だけ)
// - サブメッシュごとに、そのマテリアルのスロットの materials で描く(片面は裏を捨てる。アルファで抜くものは抜く)。
//   空・読み込み中・失敗したもの、shader::mesh_preview_max_materials を超えるスロットは既定の白
// - ブレンドシェイプは morph_weights の重みで変える(ターゲットの順。足りなければ既定の重み。shader::mesh_preview_max_morph_targets まで)。
//   スキンはバインドポーズのまま
// - 光は light_direction から(影なし)と環境光(material_preview と同じ)

#include "ne/render/material_assets.h"
#include "ne/render/mesh_assets.h"

#include <glm/glm.hpp>

#include <vector>

namespace ne::render
{
    enum class mesh_preview_mode : u32
    {
        material,       // マテリアルで描き、光を当てる
        normals,        // 法線を色で見せる
        tangents,       // 接線を色で見せる
        uv_checker,     // UV を市松模様で見せる
        submeshes,      // サブメッシュごとに色を分ける
        lods,           // LOD ごとに色を分ける
        bone_weights,   // ボーンの重み(selected_joint。無ければ影響するボーンの数)
    };

    struct mesh_preview
    {
        mesh_asset mesh;
        std::vector<material_asset> materials;            // 描くマテリアル(マテリアルのスロットの順)
        u32 lod = 0;                                      // 描く LOD(LOD の数を超えれば最後の LOD)
        mesh_preview_mode mode = mesh_preview_mode::material;
        i32 selected_joint = -1;                          // ボーンの重みで見るボーン(スキンのジョイントの番号)。-1 なら無し
        std::vector<float> morph_weights;                 // ブレンドシェイプの重み(ターゲットの順)
        glm::vec3 light_direction = glm::normalize( glm::vec3( -0.5f, -0.6f, -0.6f ) );   // 光が進む向き(ワールド空間)
        glm::vec3 light_illuminance = glm::vec3( 8.0f );                                  // 光の照度(線形 RGB)
    };
}
