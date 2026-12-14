#pragma once

// FBX のメッシュを mesh_data に足す(src だけが読む): 位置・法線・接線・UV・インデックス、スキン、ブレンドシェイプ

#include "fbx_animation.h"
#include "mesh_data.h"
#include "model_import_util.h"

#include <ufbx.h>

#include <optional>
#include <string>
#include <vector>

namespace ne::cook::fbx
{
    struct mesh_reader
    {
        explicit mesh_reader( mesh_data& target ) : mesh( target ) {}

        // メッシュのマテリアルの範囲ごとに1つのサブメッシュを足す(place を焼き込む)。
        // skin: メッシュのスキン(place は単位行列。頂点はバインドポーズのメッシュの空間)。nullptr ならスキン無し
        void add_mesh( const ufbx_node& node, const ufbx_mesh& source, const mesh_placement& place, const ufbx_skin_deformer* skin );

        // 読む前に決めるもの
        mesh_data& mesh;
        const skin_palette* palette = nullptr;      // スキンのクラスター → スキンのジョイント(スキンのあるファイルだけ)
        u32 skin_joint_count = 0;
        std::vector<u32> material_remap;            // ufbx のマテリアル(typed_id)→ 出力の番号

        // 読んだ結果
        std::vector<morph_channel> morph_channels;   // アニメーションの重みが動かす
        std::optional<u32> default_material_index;   // 足した既定のマテリアル(マテリアルの無い面用。足していなければ無し)
        u32 skipped_faces = 0;          // 点と線の面
        u32 unweighted_vertices = 0;    // スキンのあるメッシュで重みの無い頂点
        u32 invalid_joints = 0;         // 範囲外のジョイントを指す重み
        u32 extra_skins = 0;            // メッシュの 2 つ目からのスキン(最初のものだけを使う。import_fbx() が数える)

    private:
        // ブレンドシェイプのターゲット(メッシュのインスタンスごと)
        struct shape_target
        {
            const ufbx_blend_shape* shape = nullptr;
            u32 index = 0;
        };

        std::vector<shape_target> add_morph_targets( const ufbx_mesh& source, const std::string& name );
        // マテリアルの範囲の面を三角形にして足す。同じ属性の組の角は1つの頂点にする
        void add_part( const ufbx_node& node, const ufbx_mesh& source, const ufbx_mesh_part& part, const mesh_placement& place, const ufbx_skin_deformer* skin,
                       const std::vector<shape_target>& targets );
        void add_vertex( const ufbx_mesh& source, u32 corner, const mesh_placement& place, bool has_tangents );
        void add_lightmap_uv( const ufbx_mesh& source, u32 corner );
        void add_skin( const ufbx_skin_deformer& skin, const std::vector<u32>& logical );
        // ブレンドシェイプの差分(メッシュの空間へ。位置は linear、法線は法線の行列)。logical は足した頂点ごとの ufbx の頂点
        void add_morph_deltas( const std::vector<shape_target>& targets, const std::vector<u32>& logical, u32 first_vertex, const mesh_placement& place );
        u32 material_for( const ufbx_node& node, const ufbx_mesh& source, u32 part_material );
    };
}
