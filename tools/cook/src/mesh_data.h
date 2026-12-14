#pragma once

#include "ne/asset/mesh_format.h"
#include "ne/core/types.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ne::cook
{
    // 読み込み直後のメッシュ(最適化と書き出しの前)
    struct mesh_data
    {
        struct part
        {
            u32 index_offset = 0;
            u32 index_count = 0;
            u32 material_index = 0;
        };

        std::vector<float> positions;   // xyz × 頂点数
        std::vector<asset::mesh_format::vertex_attributes> attributes;
        std::vector<u32> indices;
        std::vector<float> lightmap_uvs;   // ライトマップの UV(uv × 頂点数)。元のファイルに 2 つ目の UV があれば読む。無ければ空
        std::vector<asset::mesh_format::skin_vertex> skin;   // スキンのあるメッシュだけ(頂点数と同じ)
        std::optional<asset::mesh_format::skin_info> skin_info;   // スケルトンの GUID は cook が後で入れる
        std::vector<part> parts;
        // マテリアルのスロット(parts の material_index の番号)。.nmesh にはスロットの名前と既定のマテリアルだけを書く
        // (マテリアルの値とテクスチャは取り込みが .nmat にする: model_materials)
        std::vector<i32> material_sources;         // スロットごとの元ファイルのマテリアルの番号(既定のマテリアルは -1)。スロットの数はこの数
        std::vector<std::string> material_names;   // スロットの名前(material_sources と同じ並び。足りない分は空)。cook が入れる
        std::vector<guid> material_ids;            // スロットの既定のマテリアル(.nmat。material_sources と同じ並び。足りない分・無効は既定)。cook が入れる

        std::size_t material_count() const noexcept { return material_sources.size(); }
        i32 material_source( std::size_t material ) const noexcept
        {
            return material < material_sources.size() ? material_sources[ material ] : -1;
        }

        // ブレンドシェイプ(モーフターゲット)。差分は頂点ごとに密に持つ(頂点数と同じ。書き出すときに疎にする)。
        // 頂点はまだ既定の重みを焼き込んでいない(build_mesh_file() が焼き込む)
        struct morph_vertex
        {
            float position[ 3 ];
            float normal[ 3 ];
            float tangent[ 3 ];
        };
        struct morph_target
        {
            std::string name;
            float default_weight = 0.0f;
            std::vector<morph_vertex> deltas;
        };
        std::vector<morph_target> morphs;

        u32 vertex_count() const noexcept { return static_cast<u32>( attributes.size() ); }
    };
}
