#include "body_store.h"

#include "ne/core/log.h"
#include "ne/scene/hierarchy.h"

#include <algorithm>
#include <variant>

namespace ne::physics::detail
{
    JPH::RefConst<JPH::Shape> make_shape( const shape& s, const glm::vec3& scale )
    {
        constexpr float min_size = 1e-3f;
        const glm::vec3 a = glm::abs( scale );
        const float uniform = std::max( { a.x, a.y, a.z } );
        if( const auto* box = std::get_if<box_shape>( &s ) )
        {
            return new JPH::BoxShape( to_jolt( glm::max( box->half_extents * a, glm::vec3( min_size ) ) ) );
        }
        if( const auto* sphere = std::get_if<sphere_shape>( &s ) )
        {
            return new JPH::SphereShape( std::max( sphere->radius * uniform, min_size ) );
        }
        const auto* capsule_ptr = std::get_if<capsule_shape>( &s );
        if( capsule_ptr == nullptr )
        {
            return nullptr;   // mesh_shape
        }
        const capsule_shape capsule = scaled_capsule( *capsule_ptr, scale );
        const float radius = std::max( capsule.radius, min_size );
        const float half_height = capsule.half_height;
        if( half_height <= 0.0f )
        {
            return new JPH::SphereShape( radius );
        }
        return new JPH::CapsuleShape( half_height, radius );
    }

    namespace
    {
        void add_bodies( JPH::BodyInterface& bodies, std::vector<JPH::BodyID>& ids, JPH::EActivation activation )
        {
            if( ids.empty() )
            {
                return;
            }
            const JPH::BodyInterface::AddState state = bodies.AddBodiesPrepare( ids.data(), static_cast<int>( ids.size() ) );
            bodies.AddBodiesFinalize( ids.data(), static_cast<int>( ids.size() ), state, activation );
            ids.clear();
        }
    }

    body_store::body_store( entt::registry& registry, context::impl& meshes, jolt_system& jolt, u32 max_bodies )
        : m_registry( registry ), m_meshes( meshes ), m_jolt( jolt ), m_max_bodies( max_bodies )
    {
    }

    void body_store::collect_ready_meshes()
    {
        if( m_waiting.empty() )
        {
            return;
        }
        std::vector<entt::entity> done;
        for( const entt::entity e : m_waiting )
        {
            const collider* c = m_registry.valid( e ) ? m_registry.try_get<collider>( e ) : nullptr;
            const auto* mesh = c != nullptr ? std::get_if<mesh_shape>( &c->shape ) : nullptr;
            if( mesh == nullptr || m_meshes.find_mesh( mesh->mesh ).status != mesh_status::loading )
            {
                done.push_back( e );
            }
        }
        for( const entt::entity e : done )
        {
            m_waiting.remove( e );
            if( m_registry.valid( e ) )
            {
                m_pending.add( e );
            }
        }
    }

    std::vector<entt::entity> body_store::take_pending()
    {
        std::vector<entt::entity> entities( m_pending.begin(), m_pending.end() );
        m_pending.clear();
        return entities;
    }

    bool body_store::create( entt::entity e, batch& added )
    {
        const collider& c = m_registry.get<collider>( e );
        const scene::transform t = scene::world_pose( m_registry, e );
        const rigid_body* rb = m_registry.try_get<rigid_body>( e );

        body_kind kind = body_kind::static_body;
        JPH::EMotionType motion = JPH::EMotionType::Static;
        if( rb != nullptr )
        {
            kind = rb->motion == motion_type::dynamic ? body_kind::dynamic : body_kind::kinematic;
            motion = rb->motion == motion_type::dynamic ? JPH::EMotionType::Dynamic : JPH::EMotionType::Kinematic;
        }

        JPH::RefConst<JPH::Shape> body_shape = make_shape( c.shape, t.scale );
        if( const auto* mesh = std::get_if<mesh_shape>( &c.shape ) )
        {
            if( kind == body_kind::dynamic )
            {
                log_warning( "物理: メッシュコライダーは dynamic に使えません(static か kinematic にする)" );
                return false;
            }
            const mesh_lookup found = m_meshes.find_mesh( mesh->mesh );
            if( found.status == mesh_status::loading )
            {
                m_waiting.add( e );   // 形ができたら作る
                return false;
            }
            if( found.status == mesh_status::failed )
            {
                return false;
            }
            body_shape = t.scale == glm::vec3( 1.0f ) ? found.shape : new JPH::ScaledShape( found.shape, to_jolt( t.scale ) );
        }

        JPH::BodyCreationSettings settings( body_shape, to_jolt( t.position ), to_jolt( t.rotation ), motion,
                                            object_layer( c.layer, kind != body_kind::static_body ) );
        settings.mFriction = c.friction;
        settings.mRestitution = c.restitution;
        settings.mUserData = make_user_data( e, c.report_contacts );
        if( rb != nullptr )
        {
            settings.mLinearDamping = rb->linear_damping;
            settings.mAngularDamping = rb->angular_damping;
            settings.mGravityFactor = rb->gravity_factor;
            settings.mAllowSleeping = rb->allow_sleeping;
            settings.mMotionQuality = rb->continuous ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete;
            if( rb->mass > 0.0f && kind == body_kind::dynamic )
            {
                settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
                settings.mMassPropertiesOverride.mMass = rb->mass;
            }
        }

        JPH::Body* body = m_jolt.bodies().CreateBody( settings );
        if( body == nullptr )
        {
            if( !m_warned_body_limit )
            {
                log_warning( "物理: 物体の数が上限({})に達しました。これ以上の collider は無視します", m_max_bodies );
                m_warned_body_limit = true;
            }
            return false;
        }

        m_registry.emplace<body_state>( e, body_state{ .id = body->GetID(), .kind = kind, .scale = t.scale, .previous = t, .current = t } );
        // static と kinematic は起こさずに加える(kinematic は動かしたときに起きる)
        ( kind == body_kind::dynamic ? added.active : added.inactive ).push_back( body->GetID() );
        return true;
    }

    void body_store::add( batch& added )
    {
        const bool many = added.inactive.size() + added.active.size() > 64;
        add_bodies( m_jolt.bodies(), added.inactive, JPH::EActivation::DontActivate );
        add_bodies( m_jolt.bodies(), added.active, JPH::EActivation::Activate );
        if( many )
        {
            m_jolt.system().OptimizeBroadPhase();   // まとめて追加したら広域判定の木を作り直す(最初のステップが速くなる)
        }
    }

    void body_store::destroy_removed()
    {
        if( m_removed.empty() )
        {
            return;
        }
        JPH::BodyInterface& bodies = m_jolt.bodies();
        bodies.RemoveBodies( m_removed.data(), static_cast<int>( m_removed.size() ) );
        bodies.DestroyBodies( m_removed.data(), static_cast<int>( m_removed.size() ) );
        m_removed.clear();
    }
}
