#include "body_motion.h"

#include "ne/scene/entity_set.h"

namespace ne::physics::detail
{
    body_motion::body_motion( entt::registry& registry, jolt_system& jolt ) : m_registry( registry ), m_jolt( jolt ) {}

    void body_motion::add( entt::entity e, body_kind kind )
    {
        switch( kind )
        {
        case body_kind::static_body:
            break;
        case body_kind::kinematic:
            m_kinematics.push( e );
            break;
        case body_kind::dynamic:
            m_tracked.push( e );
            break;
        }
    }

    void body_motion::forget( entt::entity e )
    {
        m_tracked.remove( e );
        m_kinematics.remove( e );
    }

    void body_motion::move( entt::entity e, body_state& state, const scene::transform& t )
    {
        JPH::BodyInterface& bodies = m_jolt.bodies();
        switch( state.kind )
        {
        case body_kind::static_body:
        {
            // 動かす前と後の範囲で眠っている物体を起こす(載っていた物体が宙に浮いたままにならないように)
            JPH::AABox bounds = bodies.GetTransformedShape( state.id ).GetWorldSpaceBounds();
            bodies.SetPositionAndRotation( state.id, to_jolt( t.position ), to_jolt( t.rotation ), JPH::EActivation::DontActivate );
            bounds.Encapsulate( bodies.GetTransformedShape( state.id ).GetWorldSpaceBounds() );
            bounds.ExpandBy( JPH::Vec3::sReplicate( 0.1f ) );
            bodies.ActivateBodiesInAABox( bounds, {}, {} );
            state.previous = state.current = t;
            break;
        }
        case body_kind::dynamic:
            bodies.SetPositionAndRotation( state.id, to_jolt( t.position ), to_jolt( t.rotation ), JPH::EActivation::Activate );
            state.previous = state.current = t;   // 瞬間移動なので補間しない
            scene::add_unique( m_tracked, e );
            break;
        case body_kind::kinematic:
            state.current = t;
            state.target_changed = true;
            break;
        }
    }

    void body_motion::move_kinematics( float dt, u32 index, u32 count )
    {
        JPH::BodyInterface& bodies = m_jolt.bodies();
        for( const entt::entity e : m_kinematics )
        {
            body_state& state = m_registry.get<body_state>( e );
            if( state.target_changed )
            {
                const scene::transform target =
                    scene::interpolate( state.previous, state.current, static_cast<float>( index + 1 ) / static_cast<float>( count ) );
                bodies.MoveKinematic( state.id, to_jolt( target.position ), to_jolt( target.rotation ), dt );
                state.kinematic_moving = true;
            }
            else if( state.kinematic_moving )
            {
                // 目標に着いた: 同じ位置への移動で速度を 0 にする(そうしないと動き続ける)
                bodies.MoveKinematic( state.id, to_jolt( state.current.position ), to_jolt( state.current.rotation ), dt );
                state.kinematic_moving = false;
            }
        }
    }

    void body_motion::read_dynamic_bodies()
    {
        JPH::BodyInterface& bodies = m_jolt.bodies();
        m_active_ids.clear();
        m_jolt.system().GetActiveBodies( JPH::EBodyType::RigidBody, m_active_ids );
        for( const JPH::BodyID id : m_active_ids )
        {
            const entt::entity e = entity_of( bodies.GetUserData( id ) );
            const body_state* state = m_registry.try_get<body_state>( e );
            if( state != nullptr && state->kind == body_kind::dynamic )
            {
                scene::add_unique( m_tracked, e );
            }
        }

        m_settling.clear();
        for( const entt::entity e : m_tracked )
        {
            body_state& state = m_registry.get<body_state>( e );
            state.previous = state.current;
            JPH::RVec3 position;
            JPH::Quat rotation;
            bodies.GetPositionAndRotation( state.id, position, rotation );
            state.current.position = to_glm( JPH::Vec3( position ) );
            state.current.rotation = to_glm( rotation );
            if( !bodies.IsActive( state.id ) && state.previous.position == state.current.position &&
                state.previous.rotation == state.current.rotation )
            {
                m_settling.push_back( e );   // 眠った: このフレームに最後のトランスフォームを書いて、対象から外す
            }
        }
        for( const entt::entity e : m_settling )
        {
            m_tracked.remove( e );
            m_settled.push_back( e );
        }
    }

    void body_motion::finish_kinematic_targets()
    {
        for( const entt::entity e : m_kinematics )
        {
            body_state& state = m_registry.get<body_state>( e );
            if( state.target_changed )
            {
                state.previous = state.current;
                state.target_changed = false;
            }
        }
    }
}
