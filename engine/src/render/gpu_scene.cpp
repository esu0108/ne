#include "ne/render/gpu_scene.h"

#include "deformer.h"
#include "gpu_buffers.h"
#include "lod_states.h"
#include "mesh_table.h"

#include "ne/interop/deform.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace ne::render
{
    using detail::as_bytes;
    using detail::ensure_buffer;

    namespace
    {
        constexpr u32 initial_instance_capacity = 1024;

        constexpr shader::instance_deform no_deform = { shader::invalid_index, shader::invalid_index, shader::invalid_index, shader::invalid_index };
        const shader::instance_lightmap no_lightmap = { glm::vec4( 1.0f, 1.0f, 0.0f, 0.0f ), shader::invalid_index, shader::invalid_index, 0, 0 };
    }

    gpu_scene::gpu_scene( rhi::device& device, material_loader load_material )
        : m_device( device ),
          m_meshes( std::make_unique<detail::mesh_table>( device, std::move( load_material ) ) ),
          m_lod( std::make_unique<detail::lod_states>( device ) ),
          m_deformer( std::make_unique<detail::deformer>( device ) )
    {
    }

    gpu_scene::~gpu_scene() = default;   // バッファは、GPU の使用が終わってから解放される

    void gpu_scene::ensure_instance_capacity( u32 count )
    {
        if( count <= m_instance_capacity && m_instance_buffer )
        {
            return;
        }

        u32 capacity = std::max( m_instance_capacity, initial_instance_capacity );
        while( capacity < count )
        {
            capacity *= 2;
        }

        u64 instance_size = 0;
        u64 previous_size = 0;
        u64 mesh_size = 0;
        u64 skin_size = 0;
        u64 lightmap_size = 0;
        rhi::unique_buffer instance_buffer;
        rhi::unique_buffer previous_buffer;
        rhi::unique_buffer mesh_buffer;
        rhi::unique_buffer skins;
        rhi::unique_buffer lightmap_buffer;
        const bool created =
            ensure_buffer( m_device, instance_buffer, instance_size, static_cast<u64>( capacity ) * sizeof( shader::instance ),
                           "ne.gpu_scene.instances" ) &&
            ensure_buffer( m_device, previous_buffer, previous_size, static_cast<u64>( capacity ) * sizeof( shader::affine_rows ),
                           "ne.gpu_scene.previous_worlds" ) &&
            ensure_buffer( m_device, mesh_buffer, mesh_size, static_cast<u64>( capacity ) * sizeof( u32 ),
                           "ne.gpu_scene.instance_meshes" ) &&
            ensure_buffer( m_device, skins, skin_size, static_cast<u64>( capacity ) * sizeof( shader::instance_deform ),
                           "ne.gpu_scene.instance_deforms" ) &&
            ensure_buffer( m_device, lightmap_buffer, lightmap_size, static_cast<u64>( capacity ) * sizeof( shader::instance_lightmap ),
                           "ne.gpu_scene.instance_lightmaps" );
        if( !created )
        {
            return;   // 作れた分は、ここで解放される
        }

        // 前のバッファは、使用中のフレームが終わってから解放される
        m_instance_buffer = std::move( instance_buffer );
        m_previous_world_buffer = std::move( previous_buffer );
        m_instance_mesh_buffer = std::move( mesh_buffer );
        m_instance_deform_buffer = std::move( skins );
        m_instance_lightmap_buffer = std::move( lightmap_buffer );
        m_instance_capacity = capacity;
        m_full_upload = true;   // 新しいバッファには何も入っていないので全体を書く
        m_lod->resize( capacity );   // LOD の状態の枠も同じ数に作り直す
    }

    u32 gpu_scene::lod_slot_for( u64 view_key ) { return m_lod->slot_for( view_key, m_revision ); }
    u32 gpu_scene::lod_slot_count() const noexcept { return m_lod->count(); }
    const std::vector<gpu_scene::mesh_record>& gpu_scene::meshes() const noexcept { return m_meshes->records(); }
    const std::vector<shader::draw_group>& gpu_scene::groups() const noexcept { return m_meshes->groups(); }
    const std::vector<shader::material>& gpu_scene::materials() const noexcept { return m_meshes->materials(); }
    rhi::buffer_handle gpu_scene::material_buffer() const noexcept { return m_meshes->material_buffer(); }
    u32 gpu_scene::normal_group_count() const noexcept { return m_meshes->normal_group_count(); }

    void gpu_scene::mark_dirty( u32 slot, u8 buffers )
    {
        if( slot >= m_dirty_flags.size() )
        {
            m_dirty_flags.resize( m_instances.size(), 0 );
        }
        if( !m_dirty_flags[ slot ] )
        {
            m_dirty_slots.push_back( slot );
        }
        m_dirty_flags[ slot ] = static_cast<u8>( m_dirty_flags[ slot ] | buffers );
        m_dirty_buffers = static_cast<u8>( m_dirty_buffers | buffers );
    }

    void gpu_scene::update_bounds( u32 slot )
    {
        shader::instance& data = m_data[ slot ];
        const float( &m )[ 3 ][ 4 ] = data.world.rows;
        const gpu_mesh* mesh = ( *m_meshes )[ m_instances[ slot ].mesh_index ].mesh.get();
        if( !mesh )
        {
            // 読み込み中: 描画グループが無いので描かれない。位置だけ入れておく
            data.bounds_center = glm::vec3( m[ 0 ][ 3 ], m[ 1 ][ 3 ], m[ 2 ][ 3 ] );
            data.bounds_radius = 0.0f;
            return;
        }

        // 境界球をワールド空間へ(半径は最大の軸スケールで拡大する)
        const float* c = mesh->bounds.center;
        for( int r = 0; r < 3; ++r )
        {
            data.bounds_center[ r ] = m[ r ][ 0 ] * c[ 0 ] + m[ r ][ 1 ] * c[ 1 ] + m[ r ][ 2 ] * c[ 2 ] + m[ r ][ 3 ];
        }
        float max_scale_sq = 0.0f;
        for( int axis = 0; axis < 3; ++axis )
        {
            const float sq = m[ 0 ][ axis ] * m[ 0 ][ axis ] + m[ 1 ][ axis ] * m[ 1 ][ axis ] + m[ 2 ][ axis ] * m[ 2 ][ axis ];
            max_scale_sq = std::max( max_scale_sq, sq );
        }
        data.bounds_radius = mesh->bounds.radius * std::sqrt( max_scale_sq );
    }

    void gpu_scene::set_instance( u32 slot, const glm::mat4& world, u32 mesh_index, u32 flags, bool added )
    {
        instance& target = m_instances[ slot ];
        const u32 previous_mesh = m_mesh_indices[ slot ];
        if( target.mesh_index != mesh_index || m_mesh_indices[ slot ] == invalid_slot )
        {
            if( m_mesh_indices[ slot ] != invalid_slot )
            {
                m_meshes->remove_instance( target.mesh_index );
            }
            m_meshes->add_instance( mesh_index );
            target.mesh_index = mesh_index;
        }
        NE_ASSERT( mesh_index < ( 1u << shader::instance_mesh_bits ) );
        target.flags = flags;
        m_mesh_indices[ slot ] = mesh_index | ( flags << shader::instance_mesh_bits );

        m_data[ slot ].world = math::to_affine_rows( world );
        if( added )
        {
            m_previous_worlds[ slot ] = m_data[ slot ].world;   // 前のフレームには無かったので、動いていないことにする
        }
        else
        {
            m_moved_slots.push_back( slot );   // previous_worlds は動く前のまま。次の apply() で今の行列にする
        }
        update_bounds( slot );
        // 新しいスロットはすべてのバッファ。前からあれば行列と、変わったときだけメッシュの番号
        mark_dirty( slot, added ? static_cast<u8>( dirty_all ) : static_cast<u8>( dirty_instance | ( previous_mesh != m_mesh_indices[ slot ] ? dirty_mesh : 0 ) ) );
    }

    void gpu_scene::refresh_meshes()
    {
        const std::vector<u32> became_ready = m_meshes->refresh();
        if( became_ready.empty() )
        {
            return;
        }
        // 読み込み中は境界球が無かったので計算し直す
        for( u32 slot = 0; slot < m_instances.size(); ++slot )
        {
            if( std::find( became_ready.begin(), became_ready.end(), m_instances[ slot ].mesh_index ) != became_ready.end() )
            {
                update_bounds( slot );
                refresh_lightmap_uvs( slot );
                mark_dirty( slot, dirty_instance );
                record_change( slot );
            }
        }
    }

    // 前のフレームの行列を進める → 消す → 足す・変える → メッシュと描画の表 → 変形
    void gpu_scene::apply( const scene::scene_delta& delta )
    {
        ++m_revision;
        m_lod->next_frame( m_revision );
        m_changes.clear();
        carry_previous_worlds();
        for( const entt::entity entity : delta.removed )
        {
            remove_instance( entity );
        }
        for( const scene::render_instance_update& update : delta.updated )
        {
            update_instance( update );
        }
        drop_removed_dirty_slots();
        refresh_meshes();
        ensure_instance_capacity( static_cast<u32>( m_instances.size() ) );
        m_meshes->rebuild();
        apply_deformations( delta );
    }

    // 前のフレームに動いたものは、前のフレームの行列 = 今の行列(このフレームにまた動けば、それが動く前の行列になる)
    void gpu_scene::carry_previous_worlds()
    {
        for( const u32 slot : m_moved_slots )
        {
            m_previous_worlds[ slot ] = m_data[ slot ].world;
            mark_dirty( slot, dirty_previous );
        }
        m_moved_slots.clear();
    }

    // 末尾のインスタンスを空いたスロットへ移す
    void gpu_scene::remove_instance( entt::entity entity )
    {
        const u32 index = entt::to_entity( entity );
        if( index >= m_slot_of.size() || m_slot_of[ index ] == invalid_slot )
        {
            return;   // 描画対象ではなかった
        }
        const u32 slot = m_slot_of[ index ];
        if( m_instances[ slot ].entity != entity )
        {
            return;   // 同じ番号の別世代(既に入れ替わっている)
        }
        record_change( slot );   // 消える前の場所
        m_meshes->remove_instance( m_instances[ slot ].mesh_index );

        const u32 last = static_cast<u32>( m_instances.size() ) - 1;
        if( slot != last )
        {
            m_instances[ slot ] = m_instances[ last ];
            m_data[ slot ] = m_data[ last ];
            m_previous_worlds[ slot ] = m_previous_worlds[ last ];
            m_mesh_indices[ slot ] = m_mesh_indices[ last ];
            m_deforms[ slot ] = m_deforms[ last ];
            m_lightmaps[ slot ] = m_lightmaps[ last ];
            m_slot_of[ entt::to_entity( m_instances[ slot ].entity ) ] = slot;
            mark_dirty( slot, dirty_all );
        }
        m_instances.pop_back();
        m_data.pop_back();
        m_previous_worlds.pop_back();
        m_mesh_indices.pop_back();
        m_deforms.pop_back();
        m_lightmaps.pop_back();
        m_slot_of[ index ] = invalid_slot;
    }

    // 無ければスロットを足し、行列・メッシュ・マークを書く
    void gpu_scene::update_instance( const scene::render_instance_update& update )
    {
        if( !update.mesh )
        {
            return;   // scene は空の参照を削除として送るので、通常は来ない
        }
        const u32 index = entt::to_entity( update.entity );
        if( index >= m_slot_of.size() )
        {
            m_slot_of.resize( index + 1, invalid_slot );
        }
        u32 slot = m_slot_of[ index ];
        if( slot != invalid_slot && m_instances[ slot ].entity != update.entity )
        {
            slot = invalid_slot;   // 古い世代の残り(通常は削除で消えている)
        }
        const bool added = slot == invalid_slot;
        if( added )
        {
            slot = static_cast<u32>( m_instances.size() );
            m_instances.push_back( { update.entity, 0, 0 } );
            m_data.emplace_back();
            m_previous_worlds.emplace_back();
            m_mesh_indices.push_back( invalid_slot );   // set_instance() でメッシュを数える
            m_deforms.push_back( no_deform );
            m_lightmaps.push_back( no_lightmap );
            m_slot_of[ index ] = slot;
        }
        const u32 flags = ( update.cast_shadows ? shader::instance_flag_cast_shadows : 0u ) |
                          ( update.static_object ? shader::instance_flag_static : 0u ) | ( update.ground ? shader::instance_flag_ground : 0u );
        if( !added )
        {
            record_change( slot );   // 動く前の場所
        }
        set_instance( slot, update.world, m_meshes->add( update.mesh, update.materials ), flags, added );
        set_lightmap( slot, update.lightmap );
        record_change( slot );
    }

    void gpu_scene::set_lightmap( u32 slot, const std::optional<scene::lightmap_instance>& lightmap )
    {
        shader::instance_lightmap data = no_lightmap;
        if( lightmap )
        {
            data.scale_offset = lightmap->scale_offset;
            data.page = lightmap->page;
        }
        data.uvs = m_lightmaps[ slot ].uvs;   // UV は refresh_lightmap_uvs() が決める
        if( std::memcmp( &data, &m_lightmaps[ slot ], sizeof( data ) ) != 0 )   // 動いただけなら送らない
        {
            m_lightmaps[ slot ] = data;
            mark_dirty( slot, dirty_lightmap );
        }
        refresh_lightmap_uvs( slot );
    }

    void gpu_scene::refresh_lightmap_uvs( u32 slot )
    {
        const gpu_mesh* mesh = ( *m_meshes )[ m_instances[ slot ].mesh_index ].mesh.get();
        const u32 uvs = mesh && mesh->lightmap_uvs ? m_device.bindless_index( mesh->lightmap_uvs ) : shader::invalid_index;
        if( m_lightmaps[ slot ].uvs != uvs )
        {
            m_lightmaps[ slot ].uvs = uvs;
            mark_dirty( slot, dirty_lightmap );
        }
    }

    void gpu_scene::record_change( u32 slot )
    {
        const shader::instance& data = m_data[ slot ];
        m_changes.push_back( { data.bounds_center, data.bounds_radius, m_instances[ slot ].flags, m_instances[ slot ].entity } );
    }

    // 削除で末尾が縮んだ分の書き換え要求は捨てる
    void gpu_scene::drop_removed_dirty_slots()
    {
        std::erase_if( m_dirty_slots, [ & ]( u32 slot ) {
            if( slot < m_instances.size() )
            {
                return false;
            }
            m_dirty_flags[ slot ] = 0;
            return true;
        } );
        m_dirty_flags.resize( m_instances.size(), 0 );
    }

    // 変形: deformer が変形するインスタンスとその場所を決め、ここでインスタンスのコピーに書く
    void gpu_scene::apply_deformations( const scene::scene_delta& delta )
    {
        m_deformer->apply( delta, [ & ]( entt::entity entity ) -> std::optional<detail::deformer::instance_ref> {
            const u32 slot = find_slot( entity );
            if( slot == invalid_slot )
            {
                return std::nullopt;
            }
            const mesh_record& record = ( *m_meshes )[ m_instances[ slot ].mesh_index ];
            if( !record.ready )
            {
                return std::nullopt;
            }
            return detail::deformer::instance_ref{ slot, m_instances[ slot ].mesh_index, record.mesh.get(), &m_data[ slot ].world };
        } );

        // 変形しなくなったもの: メッシュの頂点と境界球に戻す
        for( const entt::entity entity : m_deformer->released() )
        {
            if( const u32 slot = find_slot( entity ); slot != invalid_slot )
            {
                m_deforms[ slot ] = no_deform;
                record_change( slot );   // 変形していた形
                update_bounds( slot );
                mark_dirty( slot, static_cast<u8>( dirty_instance | dirty_deform ) );
                record_change( slot );
            }
        }
        for( const detail::deformer::placed_instance& p : m_deformer->placed() )
        {
            const bool relocated = std::memcmp( &m_deforms[ p.slot ], &p.location, sizeof( p.location ) ) != 0;
            m_deforms[ p.slot ] = p.location;
            record_change( p.slot );   // 前のフレームの形
            if( p.skinned )
            {
                if( p.skinned_bounds )
                {
                    m_data[ p.slot ].bounds_center = glm::vec3( *p.skinned_bounds );
                    m_data[ p.slot ].bounds_radius = p.skinned_bounds->w;
                }
            }
            else
            {
                widen_bounds( p.slot, p.morph_extent );
            }
            mark_dirty( p.slot, static_cast<u8>( dirty_instance | ( relocated ? dirty_deform : 0 ) ) );   // 境界球は毎フレーム変わる
            record_change( p.slot );   // このフレームの形
        }
    }

    // ブレンドシェイプだけ: メッシュの境界球を、動く距離の上限(メッシュ空間)だけ広げる
    void gpu_scene::widen_bounds( u32 slot, float extent )
    {
        update_bounds( slot );
        shader::instance& data = m_data[ slot ];
        const float( &m )[ 3 ][ 4 ] = data.world.rows;
        float max_scale_sq = 0.0f;
        for( int axis = 0; axis < 3; ++axis )
        {
            max_scale_sq = std::max( max_scale_sq, m[ 0 ][ axis ] * m[ 0 ][ axis ] + m[ 1 ][ axis ] * m[ 1 ][ axis ] + m[ 2 ][ axis ] * m[ 2 ][ axis ] );
        }
        data.bounds_radius += extent * std::sqrt( max_scale_sq );
    }

    u32 gpu_scene::find_slot( entt::entity entity ) const noexcept
    {
        const u32 index = entt::to_entity( entity );
        const u32 slot = index < m_slot_of.size() ? m_slot_of[ index ] : invalid_slot;
        return slot != invalid_slot && m_instances[ slot ].entity == entity ? slot : invalid_slot;
    }

    std::optional<u32> gpu_scene::find_instance( entt::entity entity ) const noexcept
    {
        const u32 slot = find_slot( entity );
        return slot != invalid_slot ? std::optional<u32>( slot ) : std::nullopt;
    }

    std::span<const gpu_scene::deform_batch> gpu_scene::deform_batches() const noexcept { return m_deformer->batches(); }
    rhi::buffer_handle gpu_scene::morph_weights() const noexcept { return m_deformer->morph_weights(); }
    rhi::buffer_handle gpu_scene::skin_palettes() const noexcept { return m_deformer->palettes(); }
    rhi::buffer_handle gpu_scene::deform_jobs() const noexcept { return m_deformer->jobs(); }
    u32 gpu_scene::deformed_instance_count() const noexcept { return m_deformer->instance_count(); }
    u32 gpu_scene::deformed_vertex_capacity() const noexcept { return m_deformer->vertex_capacity(); }

    gpu_scene::draw_tables gpu_scene::tables( u32 lod_slot_index ) const noexcept
    {
        draw_tables out;
        out.instances = m_instance_buffer.get();
        out.previous_worlds = m_previous_world_buffer.get();
        out.instance_meshes = m_instance_mesh_buffer.get();
        out.instance_deforms = m_instance_deform_buffer.get();
        out.instance_lightmaps = m_instance_lightmap_buffer.get();
        const detail::lod_states::buffers lod = m_lod->of( lod_slot_index );
        out.lod_states = lod.previous;
        out.next_lod_states = lod.next;
        out.deformed_positions = m_deformer->positions();
        out.deformed_previous_positions = m_deformer->previous_positions();
        out.deformed_attributes = m_deformer->attributes();
        out.instance_count = instance_count();
        m_meshes->fill( out );
        return out;
    }

    void gpu_scene::upload_targets( function_ref<void( rhi::buffer_handle )> visit ) const
    {
        m_meshes->upload_targets( visit );
        if( m_instance_buffer && !m_instances.empty() && ( !m_dirty_slots.empty() || m_full_upload ) )
        {
            const u8 buffers = m_full_upload ? static_cast<u8>( dirty_all ) : m_dirty_buffers;   // upload() が書くバッファだけ
            const std::pair<u8, rhi::buffer_handle> targets[] = {
                { dirty_instance, m_instance_buffer.get() },        { dirty_previous, m_previous_world_buffer.get() },
                { dirty_mesh, m_instance_mesh_buffer.get() },       { dirty_deform, m_instance_deform_buffer.get() },
                { dirty_lightmap, m_instance_lightmap_buffer.get() },
            };
            for( const auto& [ bit, buffer ] : targets )
            {
                if( buffers & bit )
                {
                    visit( buffer );
                }
            }
        }
        m_deformer->upload_targets( visit );
        m_lod->upload_targets( visit );
    }

    void gpu_scene::upload( rhi::command_context& context )
    {
        m_meshes->upload( context );   // 描画グループの表
        m_deformer->upload( context );
        m_lod->upload( context );      // 作ったばかりの LOD は 0(LOD 0)

        const auto clear_dirty = [ & ] {
            for( u32 slot : m_dirty_slots )
            {
                m_dirty_flags[ slot ] = 0;
            }
            m_dirty_slots.clear();
            m_dirty_buffers = 0;
            m_full_upload = false;
        };
        if( !m_instance_buffer || m_instances.empty() || m_instances.size() > m_instance_capacity )   // 広げられなかったら書かない
        {
            clear_dirty();
            return;
        }
        if( m_dirty_slots.empty() && !m_full_upload )
        {
            return;   // 変化なし(GPU 上の内容をそのまま使う)
        }

        const u32 count = static_cast<u32>( m_instances.size() );
        if( !m_full_upload )
        {
            // スロットの順に並べる(多ければマークを端から拾う方が並べ替えより速い)
            if( m_dirty_slots.size() * 8 > count )
            {
                m_dirty_slots.clear();
                for( u32 slot = 0; slot < count; ++slot )
                {
                    if( m_dirty_flags[ slot ] )
                    {
                        m_dirty_slots.push_back( slot );
                    }
                }
            }
            else
            {
                std::sort( m_dirty_slots.begin(), m_dirty_slots.end() );
            }
        }

        // マークの付いたバッファの、マークの付いた連続したスロットをまとめて 1 回のコピーにする
        const auto write = [ & ]( u8 bit, rhi::buffer_handle buffer, const auto& values ) {
            constexpr u64 stride = sizeof( values[ 0 ] );
            const auto copy = [ & ]( u32 first, u32 length ) {
                context.update_buffer( buffer, first * stride, as_bytes( values, first, length ) );
            };
            if( m_full_upload )
            {
                copy( 0, count );
                return;
            }
            if( !( m_dirty_buffers & bit ) )
            {
                return;
            }
            u32 run_begin = 0;
            u32 run_end = 0;   // 空の範囲
            for( const u32 slot : m_dirty_slots )
            {
                if( !( m_dirty_flags[ slot ] & bit ) )
                {
                    continue;
                }
                if( slot != run_end || run_begin == run_end )
                {
                    if( run_begin != run_end )
                    {
                        copy( run_begin, run_end - run_begin );
                    }
                    run_begin = slot;
                }
                run_end = slot + 1;
            }
            if( run_begin != run_end )
            {
                copy( run_begin, run_end - run_begin );
            }
        };
        write( dirty_instance, m_instance_buffer.get(), m_data );
        write( dirty_previous, m_previous_world_buffer.get(), m_previous_worlds );
        write( dirty_mesh, m_instance_mesh_buffer.get(), m_mesh_indices );
        write( dirty_deform, m_instance_deform_buffer.get(), m_deforms );
        write( dirty_lightmap, m_instance_lightmap_buffer.get(), m_lightmaps );
        clear_dirty();
    }
}
