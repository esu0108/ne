#include "render/features/light_probe_statics.h"

#include "ne/render/gpu_mesh.h"
#include "ne/render/gpu_scene.h"
#include "ne/render/light_probes.h"

#include <algorithm>
#include <iterator>

namespace ne::render::features
{
    namespace
    {
        bool same_signature( const light_probe_static_tracker::signature& a, const light_probe_static_tracker::signature& b ) noexcept
        {
            return std::equal( std::begin( a.center ), std::end( a.center ), std::begin( b.center ) ) && a.radius == b.radius && a.hash == b.hash;
        }
    }

    light_probe_static_tracker::changes light_probe_static_tracker::update( const gpu_scene& gpu, u32 settle_frames )
    {
        m_removed.clear();
        m_added.clear();
        m_reset = false;
        const u64 revision = gpu.revision();
        if( m_revision && *m_revision == revision )
        {
            return { .settled = m_settled };   // このフレームはもう読んだ(同じフレームの 2 つ目のビュー)
        }
        const bool full = !m_revision || *m_revision + 1 != revision;
        m_revision = revision;
        if( full )
        {
            read_all( gpu );
        }
        else
        {
            read_changes( gpu );
            const bool changed = !m_removed.empty() || !m_added.empty();
            m_quiet_frames = changed ? 0u : std::min( m_quiet_frames + 1, settle_frames );
            m_settled = m_loading.empty() && m_quiet_frames >= settle_frames;
        }
        return { .reset = m_reset, .removed = m_removed, .added = m_added, .settled = m_settled };
    }

    void light_probe_static_tracker::read_all( const gpu_scene& gpu )
    {
        m_signatures.clear();
        m_loading.clear();
        for( u32 slot = 0; slot < gpu.instances().size(); ++slot )
        {
            const u32 key = entt::to_integral( gpu.instances()[ slot ].entity );
            bool loading = false;
            if( const std::optional<signature> sig = signature_of( gpu, slot, loading ) )
            {
                m_signatures[ key ] = *sig;
                m_added.push_back( *sig );
            }
            else if( loading )
            {
                m_loading.insert( key );
            }
        }
        m_reset = true;
        m_quiet_frames = 0;
        m_settled = false;
    }

    void light_probe_static_tracker::read_changes( const gpu_scene& gpu )
    {
        std::vector<entt::entity> entities;
        std::ranges::transform( gpu.changes(), std::back_inserter( entities ), &gpu_scene::instance_change::entity );
        std::ranges::sort( entities );
        entities.erase( std::unique( entities.begin(), entities.end() ), entities.end() );
        for( const entt::entity entity : entities )
        {
            const u32 key = entt::to_integral( entity );
            std::optional<signature> sig;
            bool loading = false;
            if( const std::optional<u32> slot = gpu.find_instance( entity ) )
            {
                sig = signature_of( gpu, *slot, loading );
            }
            if( loading )
            {
                m_loading.insert( key );
            }
            else
            {
                m_loading.erase( key );
            }
            const auto old = m_signatures.find( key );
            if( old != m_signatures.end() && sig && same_signature( old->second, *sig ) )
            {
                continue;
            }
            if( old != m_signatures.end() )
            {
                m_removed.push_back( old->second );
                m_signatures.erase( old );
            }
            if( sig )
            {
                m_added.push_back( *sig );
                m_signatures[ key ] = *sig;
            }
        }
    }

    std::optional<light_probe_static_tracker::signature> light_probe_static_tracker::signature_of( const gpu_scene& gpu, u32 slot, bool& loading )
    {
        loading = false;
        const gpu_scene::instance& instance = gpu.instances()[ slot ];
        if( ( instance.flags & shader::instance_flag_static ) == 0 )
        {
            return std::nullopt;
        }
        const gpu_scene::mesh_record& record = gpu.meshes()[ instance.mesh_index ];
        const gpu_mesh* mesh = record.ready ? record.mesh.get() : nullptr;
        if( !mesh )
        {
            loading = record.mesh.state() == asset::asset_state::loading || ( record.mesh.ready() && !record.ready );   // マテリアルを待っている
            return std::nullopt;
        }
        // 変形する物は形が毎フレーム変わるので、プローブを描き直す理由にしない
        const auto& deforms = gpu.instance_deforms();
        const shader::instance& data = gpu.instance_data()[ slot ];
        if( ( slot < deforms.size() && deforms[ slot ].base != shader::invalid_index ) || data.bounds_radius <= 0.0f )
        {
            return std::nullopt;
        }
        const bool casts = ( instance.flags & shader::instance_flag_cast_shadows ) != 0;
        // 見た目: メッシュと差し替えたマテリアル
        return static_signature_of( data.bounds_center, data.bounds_radius,
                                    light_probe_static_hash( data.world, mesh->content_hash ^ record.material_hash, casts ) );
    }
}
