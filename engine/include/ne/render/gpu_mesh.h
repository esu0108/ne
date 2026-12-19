#pragma once

// GPU に転送したメッシュ(gpu_mesh): 頂点・インデックスのバッファと、サブメッシュ・LOD の範囲。

#include "ne/asset/asset_database.h"
#include "ne/asset/mesh_file.h"
#include "ne/core/result.h"
#include "ne/rhi/device.h"

#include "ne/interop/mesh.h"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::render
{
    struct gpu_submesh
    {
        u32 index_offset = 0;
        u32 index_count = 0;
        u32 material_index = 0;
        asset::mesh_format::bounds bounds = {};
    };

    // LOD の 1 つ(サブメッシュの順に、その LOD のインデックスの範囲。マテリアルと境界は LOD 0 と同じ)
    struct gpu_lod
    {
        float error = 0.0f;   // 元のメッシュとの形の差(メッシュ空間の距離)。画面でこれが小さければ、この LOD を使える
        u32 index_count = 0;  // この LOD のインデックスの数(三角形の数 × 3)
        std::vector<gpu_submesh> submeshes;
    };

    // GPU に転送したメッシュ。シェーダーはバインドレス番号で各バッファを ByteAddressBuffer として読む(vertex pulling)
    //
    //   positions  : float3 × vertex_count
    //   attributes : shader::vertex_attributes(= mesh_format::vertex_attributes)× vertex_count
    //   indices    : u32 のインデックスバッファ(ByteAddressBuffer としても読める。レイが当たった三角形の頂点)
    //   skin       : shader::skin_vertex × vertex_count(スキンのあるメッシュだけ。スキニングの compute shader が読む)
    //   morph_ranges / morph_deltas : ブレンドシェイプ(u32 × ( vertex_count + 1 ) と shader::morph_delta。差分のあるメッシュだけ)
    //   lightmap_uvs : float2 × vertex_count(ライトマップの UV のあるメッシュだけ)
    //
    // マテリアルは持たない: サブメッシュの material_index はマテリアルのスロット(material_slots。名前付き)で、描くマテリアルは
    // mesh_renderer::materials がスロットごとに指す(空のフィールドは default_materials、それも無ければ既定のマテリアル。gpu_scene)
    struct gpu_mesh
    {
        static constexpr std::string_view asset_type = asset::mesh_format::asset_type;   // アセットの種類の名前(インスペクタが、アセットのフィールドに入れられるものを選ぶのに使う)

        guid id;
        std::string source;          // 元ファイルの名前(ログに出す。無ければ空)
        rhi::buffer_handle positions;
        rhi::buffer_handle attributes;
        rhi::buffer_handle indices;
        u32 vertex_count = 0;
        u32 index_count = 0;
        std::vector<gpu_submesh> submeshes;   // サブメッシュ(LOD 0 = 元のメッシュ)
        std::vector<gpu_lod> lods;            // LOD(LOD 0 を含む。少なくとも 1 つ。頂点とインデックスのバッファは共有する)
        asset::mesh_format::bounds bounds = {};
        std::vector<std::string> material_slots;   // マテリアルのスロットの名前(サブメッシュの material_index の番号)
        std::vector<guid> default_materials;       // スロットの既定のマテリアル(.nmat の GUID。無効なら既定のマテリアル)
        // 形の中身のハッシュ(mesh_assets が読み込んだときだけ。同じ GUID でも作り直せば変わる。ライトプローブが静的な物の変化を見分ける)
        u64 content_hash = 0;

        // スキン(skin が無効ならスキンの無いメッシュ)
        rhi::buffer_handle skin;
        guid skeleton;
        u32 skin_joint_count = 0;
        std::vector<asset::mesh_format::joint_bounds> joint_bounds;   // スキンのジョイントごとの境界球(バインドポーズ。カリングの境界に使う)

        // ブレンドシェイプ(morph_deltas が無効なら無し。頂点は既定の重みを焼き込んだ形)
        rhi::buffer_handle morph_ranges;
        rhi::buffer_handle morph_deltas;
        struct morph_target
        {
            std::string name;
            float default_weight = 0.0f;
            float max_displacement = 0.0f;   // 重み 1 あたりの位置の差分の最大(カリングの境界を広げる)
        };
        std::vector<morph_target> morph_targets;
        // ライトマップの UV(lightmap_uvs が無効なら無し。そのとき lightmap.resolution は 0)
        rhi::buffer_handle lightmap_uvs;
        asset::mesh_format::lightmap_info lightmap = {};

        // 名前のブレンドシェイプの番号(scene::morph_weights の番号)。無ければ -1
        i32 find_morph_target( std::string_view name ) const noexcept;
    };

    result<gpu_mesh> create_gpu_mesh( rhi::device& device, const asset::mesh_file_view& file, std::string_view debug_name );

    void destroy_gpu_mesh( rhi::device& device, gpu_mesh& mesh );
}
