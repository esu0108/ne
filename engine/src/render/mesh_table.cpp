#include "mesh_table.h"

#include "gpu_buffers.h"


#include <algorithm>
#include <bit>
#include <unordered_map>

namespace ne::render::detail
{
    using mesh_record = gpu_scene::mesh_record;

    namespace
    {
        // スロットのマテリアル(後ろの空の参照を詰める)
        std::span<const material_asset> trimmed( std::span<const material_asset> materials ) noexcept
        {
            while( !materials.empty() && !materials.back() )
            {
                materials = materials.first( materials.size() - 1 );
            }
            return materials;
        }

        // 組の鍵: メッシュと、スロットごとのマテリアル(空は 0)の番号
        std::vector<u32> record_key( const mesh_asset& mesh, std::span<const material_asset> materials )
        {
            std::vector<u32> key{ mesh.index() };
            for( const material_asset& m : materials )
            {
                key.push_back( m ? m.index() + 1 : 0u );
            }
            return key;
        }

        // スロットのマテリアルと既定のマテリアルのどれかが読み込み中
        bool materials_loading( const mesh_record& record ) noexcept
        {
            const auto loading = []( const material_asset& m ) { return m && m.state() == asset::asset_state::loading; };
            return std::ranges::any_of( record.materials, loading ) || std::ranges::any_of( record.defaults, loading );
        }

        // スロットのマテリアルと既定のマテリアルの中身(読めたものの content_hash。並びの順)
        u64 materials_hash( const mesh_record& record ) noexcept
        {
            u64 hash = 0;
            for( const std::vector<material_asset>* list : { &record.materials, &record.defaults } )
            {
                for( const material_asset& m : *list )
                {
                    const gpu_material* value = m.get();
                    hash = hash * 0x100000001b3ull ^ ( value ? value->content_hash : 0x9e3779b97f4a7c15ull );
                }
            }
            return hash;
        }

        // materials_hash() に、テクスチャの番号の入れ直しも加えたもの(描画の表を書き直す目安)
        u64 materials_version( const mesh_record& record ) noexcept
        {
            u64 version = materials_hash( record );
            for( const std::vector<material_asset>* list : { &record.materials, &record.defaults } )
            {
                for( const material_asset& m : *list )
                {
                    const gpu_material* value = m.get();
                    version = version * 0x100000001b3ull ^ ( value ? value->texture_changes : 0u );
                }
            }
            return version;
        }

        // スロットの描くマテリアル: mesh_renderer のフィールド、空ならメッシュの既定。読めていなければ無し(既定のマテリアル)
        const material_asset* slot_material( const mesh_record& record, u32 slot ) noexcept
        {
            if( slot < record.materials.size() && record.materials[ slot ] )
            {
                return record.materials[ slot ].get() ? &record.materials[ slot ] : nullptr;
            }
            return slot < record.defaults.size() && record.defaults[ slot ].get() ? &record.defaults[ slot ] : nullptr;
        }
    }

    u32 mesh_table::add( const mesh_asset& mesh, std::span<const material_asset> material_list )
    {
        material_list = trimmed( material_list );
        std::vector<u32> key = record_key( mesh, material_list );
        if( const auto it = m_index_of.find( key ); it != m_index_of.end() )
        {
            return it->second;
        }
        u32 index;
        if( !m_free.empty() )
        {
            index = m_free.back();
            m_free.pop_back();
        }
        else
        {
            index = static_cast<u32>( m_records.size() );
            m_records.emplace_back();
        }
        m_records[ index ] = { .mesh = mesh, .materials = { material_list.begin(), material_list.end() } };   // 強参照を1つずつ持つ
        m_index_of.emplace( std::move( key ), index );
        m_changed = true;
        return index;
    }

    // 読み込みが終わったメッシュを描画対象にし、インスタンスが無くなったメッシュを手放す
    std::vector<u32> mesh_table::refresh()
    {
        std::vector<u32> became_ready;
        for( u32 i = 0; i < m_records.size(); ++i )
        {
            mesh_record& record = m_records[ i ];
            if( !record.mesh )
            {
                continue;
            }
            if( record.instance_count == 0 )
            {
                m_index_of.erase( record_key( record.mesh, record.materials ) );
                record = {};   // 強参照を手放す(参照が無くなれば mesh_assets が解放する)
                m_free.push_back( i );
                m_changed = true;
                continue;
            }
            if( record.mesh.ready() )
            {
                resolve_defaults( record );
            }
            if( !record.ready && record.mesh.ready() && !materials_loading( record ) )
            {
                record.ready = true;
                became_ready.push_back( i );
                m_changed = true;
            }
            else if( record.ready && materials_version( record ) != record.material_version )
            {
                m_changed = true;   // マテリアルを読み直した(描画グループが指す値とフラグを書き直す)
            }
        }
        return became_ready;
    }

    void mesh_table::resolve_defaults( mesh_record& record )
    {
        const gpu_mesh* mesh = record.mesh.get();
        if( mesh == nullptr || record.defaults_for == mesh->content_hash )
        {
            return;
        }
        record.defaults.assign( mesh->default_materials.size(), material_asset{} );
        for( std::size_t slot = 0; slot < mesh->default_materials.size(); ++slot )
        {
            const bool empty = slot >= record.materials.size() || !record.materials[ slot ];
            if( empty && mesh->default_materials[ slot ] && m_load_material )
            {
                record.defaults[ slot ] = m_load_material( mesh->default_materials[ slot ] );
            }
        }
        record.defaults_for = mesh->content_hash;
        m_changed = true;
    }

    void mesh_table::add_instance( u32 index )
    {
        ++m_records[ index ].instance_count;
        m_changed = true;
    }

    void mesh_table::remove_instance( u32 index )
    {
        --m_records[ index ].instance_count;
        m_changed = true;   // 可視リストの範囲が変わる
    }

    void mesh_table::rebuild()
    {
        if( m_changed )
        {
            build();
            m_changed = false;
        }
    }

    void mesh_table::build()
    {
        m_mesh_draws.resize( m_records.size() );
        m_groups.clear();
        u32 visible = 0;
        std::array<u32, shader::material_class_count> class_counts = {};

        // マテリアルを並べる(0 番は既定のマテリアル。同じマテリアルは 1 つ。読めなかったものは並べない: 既定のものを使う)
        m_materials.assign( 1, default_gpu_material() );
        std::unordered_map<u32, u32> material_slot;   // material_asset::index() → m_materials の番号
        for( mesh_record& record : m_records )
        {
            record.material_hash = materials_hash( record );
            record.material_version = materials_version( record );
            for( const std::vector<material_asset>* list : { &record.materials, &record.defaults } )
            {
                for( const material_asset& m : *list )
                {
                    if( const gpu_material* value = record.ready ? m.get() : nullptr; value && !material_slot.contains( m.index() ) )
                    {
                        material_slot.emplace( m.index(), static_cast<u32>( m_materials.size() ) );
                        m_materials.push_back( value->gpu );
                    }
                }
            }
        }
        ensure_buffer( m_device, m_material_buffer, m_material_buffer_size, m_materials.size() * sizeof( shader::material ), "ne.gpu_scene.materials" );
        const u32 material_count = m_device.bindless_index( m_material_buffer.get() );

        for( std::size_t i = 0; i < m_records.size(); ++i )
        {
            mesh_record& record = m_records[ i ];
            record.first_group = static_cast<u32>( m_groups.size() );
            const gpu_mesh* mesh_pointer = record.ready ? record.mesh.get() : nullptr;
            if( !mesh_pointer )
            {
                m_mesh_draws[ i ] = { record.first_group, 0, 0, 0 };   // 未使用・読み込み中・失敗: 描かない
                continue;
            }
            const gpu_mesh& mesh = *mesh_pointer;
            const u32 lod_count = std::max<u32>( static_cast<u32>( mesh.lods.size() ), 1 );
            m_mesh_draws[ i ] = { record.first_group, static_cast<u32>( mesh.submeshes.size() ), lod_count, 0 };

            const auto index_buffer = std::bit_cast<shader::uint4>( m_device.index_buffer_view( mesh.indices ) );
            const u32 positions = m_device.bindless_index( mesh.positions );
            const u32 attributes = m_device.bindless_index( mesh.attributes );
            const u32 indices = m_device.bindless_index( mesh.indices );

            for( u32 level = 0; level < lod_count; ++level )
            {
                const bool has_lods = level < mesh.lods.size() && mesh.lods[ level ].submeshes.size() == mesh.submeshes.size();
                const std::vector<gpu_submesh>& submeshes = has_lods ? mesh.lods[ level ].submeshes : mesh.submeshes;
                for( std::size_t s = 0; s < submeshes.size(); ++s )
                {
                    const gpu_submesh& submesh = submeshes[ s ];
                    // サブメッシュのスロットのマテリアル(読めたもの)。描き分けの種類もそれで決める。無ければ既定(0 番)
                    const material_asset* material = slot_material( record, submesh.material_index );
                    const u32 flags = material ? material->get()->group_flags : 0u;
                    m_groups.push_back( {
                        .index_buffer = index_buffer,
                        .index_count = submesh.index_count,
                        .first_index = submesh.index_offset,
                        .visible_base = visible,
                        .positions = positions,
                        .attributes = attributes,
                        .materials = material_count,
                        .material_index = material ? material_slot.at( material->index() ) : 0u,
                        .lod_error = has_lods ? mesh.lods[ level ].error : 0.0f,
                        .lod = level,
                        .fade_group = 0,   // 下で決める
                        .flags = flags,
                        .index_data = indices,
                    } );
                    visible += record.instance_count;   // (LOD, サブメッシュ) ごとに、そのメッシュのインスタンス数だけ使う
                    ++class_counts[ shader::material_class_of( flags ) ];
                }
            }
        }
        // 後半: 同じ並びのフェード中の組(LOD を切り替えている間のインスタンス)。可視リストもそれぞれ同じ数だけ取る
        const std::size_t normal_count = m_groups.size();
        m_groups.reserve( normal_count * 2 );
        for( std::size_t g = 0; g < normal_count; ++g )
        {
            shader::draw_group fade = m_groups[ g ];
            fade.visible_base += visible;
            fade.fade_group = static_cast<u32>( normal_count + g );
            fade.flags |= shader::draw_group_flag_fade;
            m_groups[ g ].fade_group = fade.fade_group;
            m_groups.push_back( fade );
        }
        m_normal_group_count = static_cast<u32>( normal_count );
        m_normal_visible_capacity = visible;
        m_class_group_counts = class_counts;

        ensure_buffer( m_device, m_mesh_draw_buffer, m_mesh_draw_buffer_size, m_mesh_draws.size() * sizeof( shader::mesh_draws ),
                       "ne.gpu_scene.mesh_draws" );
        ensure_buffer( m_device, m_group_buffer, m_group_buffer_size, m_groups.size() * sizeof( shader::draw_group ),
                       "ne.gpu_scene.groups" );
        m_upload = true;
    }

    void mesh_table::fill( gpu_scene::draw_tables& tables ) const noexcept
    {
        tables.mesh_draws = m_mesh_draw_buffer.get();
        tables.groups = m_group_buffer.get();
        tables.group_count = static_cast<u32>( m_groups.size() );
        tables.normal_group_count = m_normal_group_count;
        tables.normal_visible_capacity = m_normal_visible_capacity;
        tables.class_group_counts = m_class_group_counts;
    }

    void mesh_table::upload_targets( function_ref<void( rhi::buffer_handle )> visit ) const
    {
        if( m_upload && m_mesh_draw_buffer && m_group_buffer )
        {
            visit( m_mesh_draw_buffer.get() );
            visit( m_group_buffer.get() );
            if( m_material_buffer )
            {
                visit( m_material_buffer.get() );
            }
        }
    }

    void mesh_table::upload( rhi::command_context& context )
    {
        // 小さいので作り直したときは全体を書く
        if( m_upload && m_mesh_draw_buffer && m_group_buffer )
        {
            context.update_buffer( m_mesh_draw_buffer.get(), 0, as_bytes( m_mesh_draws ) );
            context.update_buffer( m_group_buffer.get(), 0, as_bytes( m_groups ) );
            if( m_material_buffer )
            {
                context.update_buffer( m_material_buffer.get(), 0, as_bytes( m_materials ) );
            }
            m_upload = false;
        }
    }
}
