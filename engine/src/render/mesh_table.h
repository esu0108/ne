#pragma once

// 描くメッシュの組と描画グループの表。engine/src/render の中だけで読む(gpu_scene が持つ)。
//
// - 組(gpu_scene::mesh_record)は、メッシュとマテリアルのスロットごとのマテリアル。同じ組のインスタンスはまとめて描く。
//   add() が組の番号を返し(同じ組は同じ番号)、add_instance() / remove_instance() がインスタンスの数を数える。インスタンスが無くなった組は refresh() で手放す
// - 表(mesh_draws・groups・マテリアルの並び)は、組・インスタンスの数・読み込みの状態が変わったときだけ作り直す。
//   マテリアルの並びの 0 番は既定のマテリアル。スロットの空のフィールドはメッシュの既定のマテリアル(gpu_mesh::default_materials。
//   gpu_scene に渡した関数で読む)、それも無い・読めなかったサブメッシュは 0 番
//   (rebuild())。描画グループの並びと可視リストの範囲は gpu_scene.h の説明のとおり

#include "ne/core/function_ref.h"
#include "ne/render/gpu_scene.h"

#include <array>
#include <map>
#include <span>
#include <vector>

namespace ne::render::detail
{
    class mesh_table
    {
    public:
        mesh_table( rhi::device& device, gpu_scene::material_loader load_material ) : m_load_material( std::move( load_material ) ), m_device( device ) {}

        u32 add( const mesh_asset& mesh, std::span<const material_asset> material_list );   // 組の番号(無ければ作る)
        void add_instance( u32 index );
        void remove_instance( u32 index );
        // 読み込みが終わった組を描画対象にし(その番号を返す)、インスタンスが無くなった組を手放す
        std::vector<u32> refresh();
        void rebuild();   // 変わっていれば表を作り直す(apply() の最後)

        const gpu_scene::mesh_record& operator[]( u32 index ) const noexcept { return m_records[ index ]; }
        const std::vector<gpu_scene::mesh_record>& records() const noexcept { return m_records; }
        const std::vector<shader::draw_group>& groups() const noexcept { return m_groups; }
        const std::vector<shader::material>& materials() const noexcept { return m_materials; }
        rhi::buffer_handle material_buffer() const noexcept { return m_material_buffer.get(); }
        u32 normal_group_count() const noexcept { return m_normal_group_count; }
        void fill( gpu_scene::draw_tables& tables ) const noexcept;   // mesh_draws・groups と組の数

        void upload_targets( function_ref<void( rhi::buffer_handle )> visit ) const;
        void upload( rhi::command_context& context );

    private:
        void build();
        void resolve_defaults( gpu_scene::mesh_record& record );   // 読めたメッシュの既定のマテリアル(空のフィールドの分)を読む

        gpu_scene::material_loader m_load_material;
        rhi::device& m_device;
        std::vector<gpu_scene::mesh_record> m_records;
        std::map<std::vector<u32>, u32> m_index_of;   // 組の鍵(メッシュとスロットのマテリアルの番号)→ 番号
        std::vector<u32> m_free;
        std::vector<shader::mesh_draws> m_mesh_draws;
        std::vector<shader::draw_group> m_groups;
        u32 m_normal_group_count = 0;
        u32 m_normal_visible_capacity = 0;
        std::array<u32, shader::material_class_count> m_class_group_counts = {};
        std::vector<shader::material> m_materials;   // マテリアルの並び(0 番は既定。GPU 上の materials のコピー)
        rhi::unique_buffer m_mesh_draw_buffer;
        rhi::unique_buffer m_group_buffer;
        rhi::unique_buffer m_material_buffer;
        u64 m_mesh_draw_buffer_size = 0;
        u64 m_group_buffer_size = 0;
        u64 m_material_buffer_size = 0;
        bool m_changed = false;   // rebuild() で作り直す
        bool m_upload = false;    // 次の upload() で書き込む
    };
}
