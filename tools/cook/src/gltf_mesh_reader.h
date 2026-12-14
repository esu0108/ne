#pragma once

// glTF のメッシュを mesh_data に足す(src だけが読む): 位置・法線・接線・UV・インデックス、スキン、ブレンドシェイプ

#include "gltf_animation.h"
#include "mesh_data.h"
#include "model_import_util.h"
#include "uv_transform.h"

#include <fastgltf/types.hpp>
#include <glm/glm.hpp>

#include <optional>
#include <string>
#include <vector>

namespace ne::cook::gltf
{
    // 読めるプリミティブ(三角形で POSITION がある)。メッシュは読めるプリミティブが 1 つでもあれば描ける
    bool is_drawable( const fastgltf::Primitive& primitive );
    bool is_drawable( const fastgltf::Mesh& mesh );

    struct mesh_reader
    {
        mesh_reader( fastgltf::Asset& source_asset, mesh_data& target ) : asset( source_asset ), mesh( target ) {}

        // メッシュのプリミティブを足す(world を焼き込む)。skinned: スキンのあるメッシュ(world は単位行列。頂点はバインドポーズのメッシュ空間)
        void add_mesh( const fastgltf::Mesh& source, std::size_t mesh_index, const glm::mat4& world, const fastgltf::Node* node, bool skinned = false );

        // 読む前に決めるもの
        fastgltf::Asset& asset;
        mesh_data& mesh;
        float scale = 1.0f;
        std::vector<u32> material_remap;   // glTF のマテリアル番号 → 出力の番号
        std::vector<uv_transform> material_uv_transforms;   // glTF のマテリアル番号 → UV に焼き込む変換(KHR_texture_transform。無ければ単位)
        u32 skin_joint_count = 0;
        std::vector<std::vector<std::string>> target_names;   // glTF のメッシュごとのブレンドシェイプの名前(extras の targetNames)

        // 読んだ結果
        std::vector<morph_range> node_morphs;   // glTF のノード → そのノードのブレンドシェイプ(アニメーションの weights が指す)
        std::optional<u32> default_material_index;   // 足した既定のマテリアル(マテリアルの無いプリミティブ用。足していなければ無し)
        u32 skipped_primitives = 0;      // 三角形でないか POSITION が無い
        u32 invalid_index_primitives = 0;   // インデックスが頂点の数を超える(読み飛ばした)
        u32 unweighted_primitives = 0;   // スキンのあるメッシュで JOINTS_0 / WEIGHTS_0 が無い
        u32 invalid_joints = 0;          // 範囲外のジョイントを指す重み

    private:
        // ブレンドシェイプのターゲットを足し、その最初の番号を返す(ノードごと。同じメッシュを別のノードで使えば別のターゲット)
        u32 add_morph_targets( const fastgltf::Mesh& source, std::size_t mesh_index, const fastgltf::Node* node );
        // 三角形のプリミティブを1つ足す(三角形でないか POSITION が無ければ読み飛ばす)
        void add_primitive( const fastgltf::Primitive& primitive, const mesh_placement& place, u32 first_target, bool skinned );
        void add_skin( const fastgltf::Primitive& primitive, u32 first_vertex, u32 vertex_count );
        // プリミティブのブレンドシェイプの差分(メッシュ空間へ。位置は linear × 拡大、法線は法線の行列、接線は linear)
        void add_morph_deltas( const fastgltf::Primitive& primitive, u32 first_target, u32 first_vertex, const glm::mat3& linear,
                               const glm::mat3& normal_matrix );
        void read_positions( const fastgltf::Accessor& accessor, u32 first_vertex, const mesh_placement& place );
        bool read_normals( const fastgltf::Primitive& primitive, u32 first_vertex, const mesh_placement& place );    // 無ければ false(三角形から求める)
        bool read_tangents( const fastgltf::Primitive& primitive, u32 first_vertex, const mesh_placement& place );   // 無ければ false(UV から求める)
        // UV を読み、マテリアルの UV の変換を焼き込む。焼き込んだ変換が UV の向きを変える(接線を求め直す)なら true
        bool read_uvs( const fastgltf::Primitive& primitive, u32 first_vertex );
        // インデックス(Options::GenerateMeshIndices により、元に無くても生成されている)。余りの頂点(3の倍数でない分)は捨て、
        // 負のスケールでは表裏が反転するので三角形の向きを戻す。インデックスの数を返す
        u32 read_indices( const fastgltf::Primitive& primitive, u32 first_vertex, u32 vertex_count, u32 first_index, bool flip_winding );
        u32 material_for( const fastgltf::Primitive& primitive );
    };
}
