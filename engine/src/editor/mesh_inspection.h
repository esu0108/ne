#pragma once

// メッシュのタブ(mesh_document)が見せる、変換済みのメッシュ(.nmesh)とスケルトン(.nskel)の中身。CPU で読んで数え、
// 3D に重ねる線(ワイヤーフレーム・境界・ボーン)と、UV の見せ方(mesh_uv_view)が使う三角形を作る。
//
//   auto inspected = mesh_inspection::read( std::move( mesh_bytes ), skeleton_bytes );   // スケルトンは無くてもよい
//   inspected->submeshes() / lods() / morphs() / bones() …
//   scene::debug_draw lines;  inspected->add_wireframe( lines, lod, color, max_edges );
//
// - ボーンの位置はバインドポーズ(スキンのジョイントは逆バインド行列の逆、ほかのジョイントは親からポーズをたどる)
// - ワイヤーフレームは三角形の辺を 1 本ずつ(共有する辺は 1 本)。多ければ max_edges で切る(切ったら true)

#include "ne/asset/mesh_file.h"
#include "ne/core/guid.h"
#include "ne/core/result.h"
#include "ne/core/types.h"
#include "ne/scene/debug_draw.h"

#include <glm/glm.hpp>

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    // GPU に置くバッファ(render::gpu_mesh と同じもの)
    enum class mesh_buffer : u8
    {
        positions,
        attributes,
        indices,        // 全部の LOD
        skin,
        morphs,         // 差分の範囲と差分
        lightmap_uvs,
    };

    struct mesh_buffer_size
    {
        mesh_buffer kind = mesh_buffer::positions;
        u64 bytes = 0;
    };

    struct mesh_submesh_info
    {
        u32 material_index = 0;   // マテリアルのスロット
        u32 index_offset = 0;
        u32 index_count = 0;
        u32 triangles() const noexcept { return index_count / 3; }
    };

    struct mesh_lod_info
    {
        u32 triangles = 0;
        float error = 0.0f;
    };

    struct mesh_morph_info
    {
        std::string name;
        float default_weight = 0.0f;
        u32 vertices = 0;   // 差分のある頂点の数
    };

    struct mesh_skin_info
    {
        guid skeleton;
        u32 bone_count = 0;          // スキンのジョイントの数
        u32 max_influences = 0;      // 1 つの頂点に効くボーンの数の最大
        float average_influences = 0.0f;
    };

    // スケルトンのジョイント 1 つ
    struct mesh_bone
    {
        std::string name;
        i32 parent = -1;       // ジョイントの番号(無ければ -1)
        i32 skin = -1;         // スキンのジョイントの番号(スキンに使わないジョイントは -1)
        u32 depth = 0;         // ルートからの深さ
        glm::vec3 position = glm::vec3( 0.0f );   // バインドポーズの位置(メッシュ空間)
    };

    // スケルトンの読め方(スキンのあるメッシュの)
    enum class skeleton_state : u8
    {
        none,         // スキンが無い
        loaded,       // 読めた(bones())
        missing,      // スケルトンのアセットが見つからない
        unreadable,   // 読めない(skeleton_problem() に理由)
    };

    class mesh_inspection
    {
    public:
        mesh_inspection() = default;
        mesh_inspection( mesh_inspection&& ) noexcept = default;   // バイトの置き場は動かない(m_view はそのまま使える)
        mesh_inspection& operator=( mesh_inspection&& ) noexcept = default;
        mesh_inspection( const mesh_inspection& ) = delete;
        mesh_inspection& operator=( const mesh_inspection& ) = delete;

        // 読めなければエラー。スキンがあってスケルトンの bytes が空なら missing、読めなければ unreadable(ボーンは無し)
        static result<mesh_inspection> read( std::vector<std::byte> mesh_bytes, std::span<const std::byte> skeleton_bytes = {} );

        const asset::mesh_file_view& file() const noexcept { return m_view; }
        u32 vertex_count() const noexcept { return m_view.info().vertex_count; }
        u32 triangle_count() const noexcept;   // LOD 0
        const asset::mesh_format::bounds& bounds() const noexcept { return m_view.info().mesh_bounds; }
        std::span<const mesh_buffer_size> buffers() const noexcept { return m_buffers; }
        u64 gpu_bytes() const noexcept;
        u32 vertex_stride() const noexcept;     // 頂点 1 つの大きさ(全部のバッファ。ブレンドシェイプの差分を除く)
        bool has_tangents() const noexcept { return m_tangents; }
        u32 uv_set_count() const noexcept { return m_view.lightmap_uvs().empty() ? 1u : 2u; }
        std::optional<u32> lightmap_resolution() const noexcept;

        std::span<const mesh_submesh_info> submeshes() const noexcept { return m_submeshes; }
        std::span<const mesh_lod_info> lods() const noexcept { return m_lods; }
        std::span<const mesh_morph_info> morphs() const noexcept { return m_morphs; }
        const std::optional<mesh_skin_info>& skin() const noexcept { return m_skin; }
        std::span<const mesh_bone> bones() const noexcept { return m_bones; }
        skeleton_state skeleton() const noexcept { return m_skeleton; }
        const std::string& skeleton_problem() const noexcept { return m_skeleton_problem; }   // unreadable の理由
        i32 bone_of_skin( i32 skin_index ) const noexcept;   // スキンのジョイントの番号 → ジョイントの番号(無ければ -1)

        // LOD のサブメッシュ submesh のインデックス(LOD の数・サブメッシュの数を超えれば空)
        std::span<const u32> lod_indices( u32 lod, u32 submesh ) const noexcept;
        // マテリアルのスロットの名前(サブメッシュの material_index の番号。名前の無いスロットは空)
        std::span<const std::string> material_slots() const noexcept { return m_slots; }
        // スロットの既定のマテリアル(material_slots と同じ並び。無ければ無効な GUID)
        std::span<const guid> default_materials() const noexcept { return m_default_materials; }
        // サブメッシュのスロット(番号が範囲の外なら 1 つ目。サブメッシュが無ければ -1)
        i32 material_slot( i32 submesh ) const noexcept;
        // UV(set 0: 頂点の UV、1: ライトマップの UV。無ければ空)
        std::vector<glm::vec2> uvs( u32 set ) const;

        // 3D に重ねる線
        bool add_wireframe( scene::debug_draw& lines, u32 lod, const glm::vec4& color, std::size_t max_edges ) const;
        void add_bounds( scene::debug_draw& lines, const glm::vec4& color ) const;
        void add_bones( scene::debug_draw& lines, i32 selected_skin, const glm::vec4& color, const glm::vec4& selected_color ) const;

    private:
        void read_skeleton( std::span<const std::byte> bytes );

        std::vector<std::byte> m_bytes;   // m_view が指す
        asset::mesh_file_view m_view;
        std::vector<mesh_buffer_size> m_buffers;
        bool m_tangents = false;
        std::vector<mesh_submesh_info> m_submeshes;
        std::vector<std::string> m_slots;
        std::vector<guid> m_default_materials;
        std::vector<mesh_lod_info> m_lods;
        std::vector<mesh_morph_info> m_morphs;
        std::optional<mesh_skin_info> m_skin;
        std::vector<mesh_bone> m_bones;
        skeleton_state m_skeleton = skeleton_state::none;
        std::string m_skeleton_problem;
    };
}
