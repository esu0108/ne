#include "jolt_system.h"

#include "ne/core/log.h"

#include <algorithm>

namespace ne::physics::detail
{
    jolt_system::jolt_system( const world_desc& desc, JPH::JobSystem& jobs )
        : m_jobs( jobs ), m_collision_steps( desc.collision_steps ), m_object_pairs( desc.layers ), m_temp( desc.temp_allocator_bytes )
    {
        m_system->Init( desc.max_bodies, 0, desc.max_body_pairs, desc.max_contact_constraints, m_broad_phase_map, m_object_vs_broad_phase,
                        m_object_pairs );
        m_system->SetGravity( to_jolt( desc.gravity ) );
        m_system->SetContactListener( &m_contacts );
    }

    void jolt_system::overlapping( const JPH::Shape& s, const scene::transform& pose, overlap_targets targets, u32 layers, JPH::BodyID ignore,
                                   std::vector<JPH::BodyID>& out ) const
    {
        out.clear();
        JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
        const JPH::BroadPhaseLayerFilter every_broad_phase_layer;
        const moving_broad_phase_filter moving;
        const query_layer_filter layer_filter( layers );
        const query_body_filter body_filter( ignore );
        m_system->GetNarrowPhaseQueryNoLock().CollideShape(
            &s, JPH::Vec3::sOne(), JPH::RMat44::sRotationTranslation( to_jolt( pose.rotation ), to_jolt( pose.position ) ), JPH::CollideShapeSettings(),
            JPH::RVec3::sZero(), collector, targets == overlap_targets::moving ? static_cast<const JPH::BroadPhaseLayerFilter&>( moving ) : every_broad_phase_layer,
            layer_filter, body_filter );
        // 同じ物体の別のサブ形状が何度も当たることがあるので、物体ごとに1つにする
        out.reserve( collector.mHits.size() );
        for( const JPH::CollideShapeResult& hit : collector.mHits )
        {
            out.push_back( hit.mBodyID2 );
        }
        std::sort( out.begin(), out.end() );
        out.erase( std::unique( out.begin(), out.end() ), out.end() );
    }

    void jolt_system::step( float dt, std::vector<contact_event>& events )
    {
        const JPH::EPhysicsUpdateError error = m_system->Update( dt, static_cast<int>( m_collision_steps ), &m_temp, &m_jobs );
        m_contacts.flush( bodies(), events );
        if( error != JPH::EPhysicsUpdateError::None && !m_warned_update_error )
        {
            log_warning( "物理: 接触の上限を超え、一部の接触を無視しました(world_desc の max_body_pairs / max_contact_constraints を増やす)" );
            m_warned_update_error = true;
        }
    }
}
