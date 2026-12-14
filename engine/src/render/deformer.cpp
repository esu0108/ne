#include "deformer.h"

#include "gpu_buffers.h"

#include "ne/core/math.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ne::render::detail
{
    namespace
    {
        constexpr u32 initial_vertices = 64 * 1024;
    }

    // このフレームに変形する1つのインスタンス
    struct deformer::request
    {
        instance_ref target;
        entt::entity entity;
        const scene::skin_update* skin;   // スキンしなければ nullptr
        u32 weights_offset;               // m_morph_weights の中。ブレンドシェイプを使わなければ invalid_index
        float morph_extent;               // ブレンドシェイプで動く距離の上限(メッシュ空間)
        u32 base;                         // 変形済みの頂点の領域の中の先頭
        bool fresh;                       // このフレームに範囲を取った(前のフレームの位置が無い)
    };

    deformer::deformer( rhi::device& device ) : m_device( device ) {}

    deformer::~deformer() = default;   // バッファは、GPU の使用が終わってから解放される

    // 集める → 使わなくなった範囲を返す → メッシュごとにジョブを並べる
    void deformer::apply( const scene::scene_delta& delta, function_ref<std::optional<instance_ref>( entt::entity )> find )
    {
        ++m_frame;
        m_parity ^= 1u;
        m_palettes.clear();
        m_jobs.clear();
        m_morph_weights.clear();
        m_batches.clear();
        m_requests.clear();
        m_placed.clear();
        m_released.clear();

        collect( delta, find );
        release_unused();
        if( m_requests.empty() )
        {
            return;
        }
        const bool recreated = ensure_capacity();
        if( m_capacity == 0 )
        {
            return;   // 領域を作れなかった(ログは ensure_buffer)
        }
        write_jobs( delta, recreated );

        ensure_buffer( m_device, m_palette_buffer, m_palette_size, m_palettes.size() * sizeof( shader::affine_rows ), "ne.gpu_scene.skin_palettes" );
        ensure_buffer( m_device, m_job_buffer, m_job_size, m_jobs.size() * sizeof( shader::deform_job ), "ne.gpu_scene.deform_jobs" );
        ensure_buffer( m_device, m_morph_weight_buffer, m_morph_weight_size, m_morph_weights.size() * sizeof( float ), "ne.gpu_scene.morph_weights" );
    }

    // 変形するインスタンス(スキンの行列か、既定と違うブレンドシェイプの重みがあるもの)を集め、範囲を取る
    void deformer::collect( const scene::scene_delta& delta, function_ref<std::optional<instance_ref>( entt::entity )> find )
    {
        m_morph_of.clear();
        for( const scene::morph_update& update : delta.morphs )
        {
            m_morph_of[ entt::to_entity( update.entity ) ] = &update;
        }
        const auto morph_of = [ & ]( entt::entity entity ) -> const scene::morph_update* {
            const auto it = m_morph_of.find( entt::to_entity( entity ) );
            return it != m_morph_of.end() && it->second->entity == entity ? it->second : nullptr;
        };

        for( const scene::skin_update& update : delta.skins )
        {
            const std::optional<instance_ref> target = find( update.entity );
            if( !target || !target->mesh->skin || update.count < target->mesh->skin_joint_count )
            {
                continue;   // スキンの無いメッシュ、読み込み中、ジョイントの数が足りない: バインドポーズのまま(ブレンドシェイプは下で)
            }
            add( *target, update.entity, &update, morph_of( update.entity ), delta );
        }
        for( const scene::morph_update& update : delta.morphs )
        {
            const auto found = m_allocations.find( entt::to_entity( update.entity ) );
            if( found != m_allocations.end() && found->second.last_frame == m_frame )
            {
                continue;   // スキンと一緒に入れた
            }
            if( const std::optional<instance_ref> target = find( update.entity ) )
            {
                add( *target, update.entity, nullptr, &update, delta );   // ブレンドシェイプだけ
            }
        }
    }

    // 1 つのインスタンスを変形の一覧に入れる(重みが既定と同じでスキンも無ければ入れない)
    void deformer::add( const instance_ref& target, entt::entity entity, const scene::skin_update* skin, const scene::morph_update* morph,
                        const scene::scene_delta& delta )
    {
        const gpu_mesh& mesh = *target.mesh;
        float extent = 0.0f;
        const u32 weights_offset = morph && mesh.morph_deltas
                                       ? add_morph_weights( mesh, std::span( delta.morph_weights ).subspan( morph->first, morph->count ), extent )
                                       : shader::invalid_index;
        if( !skin && weights_offset == shader::invalid_index )
        {
            return;   // 既定の形のまま(変形しない)
        }
        auto [ it, inserted ] = m_allocations.try_emplace( entt::to_entity( entity ) );
        allocation& a = it->second;
        bool fresh = inserted;
        if( !inserted && ( a.entity != entity || a.vertices.count != mesh.vertex_count ) )
        {
            release( a.vertices );   // 別の世代か、メッシュが変わった
            fresh = true;
        }
        if( fresh )
        {
            a.entity = entity;
            a.vertices = allocate( mesh.vertex_count );
        }
        a.last_frame = m_frame;
        m_requests.push_back( { target, entity, skin, weights_offset, extent, a.vertices.base, fresh } );
    }

    // このフレームに変形しなかったエンティティの範囲を返す
    void deformer::release_unused()
    {
        for( auto it = m_allocations.begin(); it != m_allocations.end(); )
        {
            if( it->second.last_frame == m_frame )
            {
                ++it;
                continue;
            }
            release( it->second.vertices );
            m_released.push_back( it->second.entity );
            it = m_allocations.erase( it );
        }
    }

    // メッシュごとにまとめて、バッチ・ジョブ・スキンの行列を並べ、変形済みの頂点の場所と境界球を決める
    void deformer::write_jobs( const scene::scene_delta& delta, bool recreated )
    {
        std::sort( m_requests.begin(), m_requests.end(),
                   []( const request& a, const request& b ) { return a.target.mesh_index < b.target.mesh_index; } );
        const u32 current_index = m_device.bindless_index( m_positions[ m_parity ].get() );
        const u32 previous_index = m_device.bindless_index( m_positions[ m_parity ^ 1u ].get() );
        const u32 attribute_index = m_device.bindless_index( m_attributes.get() );
        for( const request& r : m_requests )
        {
            const gpu_mesh& mesh = *r.target.mesh;
            if( m_batches.empty() || m_batches.back().positions != mesh.positions )
            {
                m_batches.push_back( { mesh.positions, mesh.attributes, mesh.skin, mesh.morph_ranges, mesh.morph_deltas, mesh.vertex_count,
                                       static_cast<u32>( m_jobs.size() ), 0 } );
            }
            ++m_batches.back().job_count;
            m_jobs.push_back( { r.skin ? static_cast<u32>( m_palettes.size() ) : shader::invalid_index, r.base, r.weights_offset, 0 } );

            placed_instance& p = m_placed.emplace_back();
            p.slot = r.target.slot;
            p.location = { r.base, current_index, r.fresh || recreated ? current_index : previous_index, attribute_index };
            p.skinned = r.skin != nullptr;
            p.morph_extent = r.morph_extent;
            if( r.skin )
            {
                const glm::mat4* palette = delta.skin_matrices.data() + r.skin->first;
                for( u32 j = 0; j < mesh.skin_joint_count; ++j )
                {
                    m_palettes.push_back( math::to_affine_rows( palette[ j ] ) );
                }
                p.skinned_bounds = skinned_bounds( r, palette );
            }
        }
    }

    // 重み − 既定の重み を並べ、その先頭を返す。どれも 0 なら並べずに invalid_index。
    // extent: ブレンドシェイプで動く距離の上限(Σ |重み − 既定の重み| × 重み 1 あたりの最大)
    u32 deformer::add_morph_weights( const gpu_mesh& mesh, std::span<const std::optional<float>> weights, float& extent )
    {
        const u32 offset = static_cast<u32>( m_morph_weights.size() );
        bool any = false;
        extent = 0.0f;
        for( std::size_t t = 0; t < mesh.morph_targets.size(); ++t )
        {
            const gpu_mesh::morph_target& target = mesh.morph_targets[ t ];
            const float w = t < weights.size() && weights[ t ] ? *weights[ t ] - target.default_weight : 0.0f;
            any = any || w != 0.0f;
            extent += std::fabs( w ) * target.max_displacement;
            m_morph_weights.push_back( w );
        }
        if( !any )
        {
            m_morph_weights.resize( offset );
            return shader::invalid_index;
        }
        return offset;
    }

    // スキン: ジョイントごとの球をスキンの行列で動かし、全部を囲む(モデル空間 → ワールド空間)。ブレンドシェイプで動く分だけ球を大きくする
    std::optional<glm::vec4> deformer::skinned_bounds( const request& r, const glm::mat4* palette )
    {
        const float( &w )[ 3 ][ 4 ] = r.target.world->rows;
        glm::mat4 world( 1.0f );
        for( int row = 0; row < 3; ++row )
        {
            for( int column = 0; column < 4; ++column )
            {
                world[ column ][ row ] = w[ row ][ column ];
            }
        }
        const gpu_mesh& mesh = *r.target.mesh;
        m_spheres.clear();   // xyz: 中心、w: 半径
        glm::vec3 lo( std::numeric_limits<float>::max() );
        glm::vec3 hi( std::numeric_limits<float>::lowest() );
        for( u32 j = 0; j < mesh.skin_joint_count && j < mesh.joint_bounds.size(); ++j )
        {
            const asset::mesh_format::joint_bounds& b = mesh.joint_bounds[ j ];
            if( b.radius < 0.0f )
            {
                continue;
            }
            const glm::mat4 m = world * palette[ j ];
            const glm::vec3 center( m * glm::vec4( b.center[ 0 ], b.center[ 1 ], b.center[ 2 ], 1.0f ) );
            const float scale = std::sqrt( std::max( { glm::dot( glm::vec3( m[ 0 ] ), glm::vec3( m[ 0 ] ) ),
                                                       glm::dot( glm::vec3( m[ 1 ] ), glm::vec3( m[ 1 ] ) ),
                                                       glm::dot( glm::vec3( m[ 2 ] ), glm::vec3( m[ 2 ] ) ) } ) );
            const float radius = ( b.radius + r.morph_extent ) * scale;
            lo = glm::min( lo, center - radius );
            hi = glm::max( hi, center + radius );
            m_spheres.push_back( glm::vec4( center, radius ) );
        }
        if( m_spheres.empty() )
        {
            return std::nullopt;
        }
        const glm::vec3 center = ( lo + hi ) * 0.5f;
        float radius = 0.0f;
        for( const glm::vec4& sp : m_spheres )
        {
            radius = std::max( radius, glm::length( glm::vec3( sp ) - center ) + sp.w );
        }
        return glm::vec4( center, radius * 1.05f );   // 主でないジョイントの重みで動く分の余裕
    }

    // first-fit で count 頂点の範囲を取る(空きが無ければ末尾から。領域の大きさは後で ensure_capacity() で合わせる)
    deformer::range deformer::allocate( u32 count )
    {
        for( std::size_t i = 0; i < m_free_ranges.size(); ++i )
        {
            range& r = m_free_ranges[ i ];
            if( r.count >= count )
            {
                const range out{ r.base, count };
                r.base += count;
                r.count -= count;
                if( r.count == 0 )
                {
                    m_free_ranges.erase( m_free_ranges.begin() + static_cast<std::ptrdiff_t>( i ) );
                }
                return out;
            }
        }
        const range out{ m_end, count };
        m_end += count;
        return out;
    }

    // 空きに戻す(隣の空きとつなげる。末尾なら m_end を縮める)
    void deformer::release( range r )
    {
        auto it = std::lower_bound( m_free_ranges.begin(), m_free_ranges.end(), r.base, []( const range& a, u32 base ) { return a.base < base; } );
        it = m_free_ranges.insert( it, r );
        if( it + 1 != m_free_ranges.end() && it->base + it->count == ( it + 1 )->base )
        {
            it->count += ( it + 1 )->count;
            m_free_ranges.erase( it + 1 );
        }
        if( it != m_free_ranges.begin() && ( it - 1 )->base + ( it - 1 )->count == it->base )
        {
            ( it - 1 )->count += it->count;
            it = m_free_ranges.erase( it ) - 1;
        }
        if( it->base + it->count == m_end )
        {
            m_end = it->base;
            m_free_ranges.erase( it );
        }
    }

    // 領域を m_end 以上にする。作り直したら true(中身は消えるので、前のフレームの位置も無い)
    bool deformer::ensure_capacity()
    {
        if( m_end <= m_capacity && m_attributes )
        {
            return false;
        }
        u32 vertices = std::max( m_capacity, initial_vertices );
        while( vertices < m_end )
        {
            vertices *= 2;
        }
        const rhi::buffer_usage usage = rhi::buffer_usage::shader_resource | rhi::buffer_usage::unordered_access;
        bool ok = true;
        for( u32 i = 0; i < 2; ++i )
        {
            ensure_buffer( m_device, m_positions[ i ], m_position_sizes[ i ], static_cast<u64>( vertices ) * sizeof( float ) * 3,
                           i == 0 ? "ne.gpu_scene.skin_positions0" : "ne.gpu_scene.skin_positions1", usage );
            ok = ok && m_positions[ i ];
        }
        ensure_buffer( m_device, m_attributes, m_attribute_size, static_cast<u64>( vertices ) * sizeof( shader::vertex_attributes ),
                       "ne.gpu_scene.deformed_attributes", usage );
        m_capacity = ok && m_attributes ? vertices : 0;
        return true;
    }

    std::span<const gpu_scene::deform_batch> deformer::batches() const noexcept
    {
        return m_capacity > 0 && m_palette_buffer && m_job_buffer && m_morph_weight_buffer ? std::span<const gpu_scene::deform_batch>( m_batches )
                                                                                           : std::span<const gpu_scene::deform_batch>();
    }

    rhi::buffer_handle deformer::positions() const noexcept { return m_capacity > 0 ? m_positions[ m_parity ].get() : rhi::buffer_handle{}; }
    rhi::buffer_handle deformer::previous_positions() const noexcept
    {
        return m_capacity > 0 ? m_positions[ m_parity ^ 1u ].get() : rhi::buffer_handle{};
    }
    rhi::buffer_handle deformer::attributes() const noexcept { return m_capacity > 0 ? m_attributes.get() : rhi::buffer_handle{}; }

    void deformer::upload_targets( function_ref<void( rhi::buffer_handle )> visit ) const
    {
        if( !batches().empty() )
        {
            visit( m_palette_buffer.get() );
            visit( m_job_buffer.get() );
            visit( m_morph_weight_buffer.get() );
        }
    }

    void deformer::upload( rhi::command_context& context )
    {
        if( !batches().empty() )
        {
            context.update_buffer( m_palette_buffer.get(), 0, as_bytes( m_palettes ) );
            context.update_buffer( m_job_buffer.get(), 0, as_bytes( m_jobs ) );
            context.update_buffer( m_morph_weight_buffer.get(), 0, as_bytes( m_morph_weights ) );
        }
    }
}
