#include "world_impl.h"

#include <algorithm>
#include <vector>

// physics_world の作成と破棄、シグナル、公開の関数と問い合わせ

namespace ne::physics
{
    using namespace detail;

    physics_world::impl::impl( context::impl& context_, scene::scene& scene_, const world_desc& desc_ )
        : registry( scene_.registry() ), jolt( desc_, *context_.jobs ), bodies( registry, context_, jolt, desc_.max_bodies ),
          motion( registry, jolt ), parents( registry ), characters( registry, jolt ), sensors( registry, jolt )
    {
        watch_rebuild<collider>();
        watch_rebuild<rigid_body>();
        watch_rebuild<character_controller>();
        connections.emplace_back( registry.on_update<scene::transform>().connect<&impl::record_move>( *this ) );
        connections.emplace_back( registry.on_destroy<body_state>().connect<&impl::release_body>( *this ) );
        connections.emplace_back( registry.on_destroy<character_state>().connect<&impl::release_character>( *this ) );
        // 物体とキャラクターは transform を持つので、エンティティが消えるときは transform も消える(センサーの中からすぐ外す)
        connections.emplace_back( registry.on_destroy<scene::transform>().connect<&impl::release_sensed>( *this ) );

        // 作る前から collider / character_controller を持っていたエンティティ
        for( const entt::entity e : registry.view<collider>() )
        {
            bodies.mark( e );
        }
        for( const entt::entity e : registry.view<character_controller>() )
        {
            bodies.mark( e );
        }
    }

    physics_world::impl::~impl()
    {
        registry.clear<character_state>();   // キャラクターは内側の物体を自分で消す
        registry.clear<body_state>();        // release_body で消す一覧に入る
        registry.clear<sensor_state>();      // 次の world が古い「中にいるもの」を引き継がない
        bodies.destroy_removed();
        // シグナルは connections が外す(この後、メンバーの破棄で)
    }

    // --- シグナル(ゲームスレッド)。記録と、消える前の後片付けだけ ---

    void physics_world::impl::record_rebuild( entt::registry&, entt::entity e )
    {
        bodies.mark( e );
    }

    // ユーザーが transform を書き換えた(親の付け替えも同じ通知で来る)。書き戻しの間の自分の patch は記録しない
    void physics_world::impl::record_move( entt::registry&, entt::entity e )
    {
        if( !writing )
        {
            moved.add( e );
        }
    }

    void physics_world::impl::release_character( entt::registry&, entt::entity e )
    {
        if( !registry.all_of<body_state>( e ) )
        {
            parents.forget( e );
        }
    }

    void physics_world::impl::release_sensed( entt::registry&, entt::entity e )
    {
        sensors.release( e );
    }

    void physics_world::impl::release_body( entt::registry&, entt::entity e )
    {
        bodies.forget( registry.get<body_state>( e ).id );
        motion.forget( e );
        parents.forget( e );
    }

    // ---------------------------------------------------------------------------

    physics_world::physics_world() = default;

    physics_world::~physics_world() = default;

    result<std::unique_ptr<physics_world>> physics_world::create( context& physics_context, scene::scene& target_scene, const world_desc& desc )
    {
        if( desc.max_bodies == 0 || desc.collision_steps == 0 )
        {
            return make_error( "physics_world: max_bodies と collision_steps は 1 以上にしてください" );
        }
        std::unique_ptr<physics_world> world( new physics_world() );
        world->m_impl = std::make_unique<impl>( *physics_context.m_impl, target_scene, desc );
        return world;
    }

    void physics_world::update( const scene::simulation_frame& frame )
    {
        m_impl->update( frame );
    }

    void physics_world::apply_changes()
    {
        m_impl->apply_changes();
    }

    void physics_world::set_linear_velocity( entt::entity entity, const glm::vec3& velocity )
    {
        if( const body_state* state = m_impl->find_dynamic( entity ) )
        {
            m_impl->jolt.bodies().SetLinearVelocity( state->id, to_jolt( velocity ) );
        }
    }

    glm::vec3 physics_world::linear_velocity( entt::entity entity ) const
    {
        if( const character_state* ch = m_impl->find_character( entity ) )
        {
            return to_glm( ch->character->GetLinearVelocity() );
        }
        if( const body_state* state = m_impl->find_body( entity ) )
        {
            return to_glm( m_impl->jolt.bodies().GetLinearVelocity( state->id ) );
        }
        return glm::vec3( 0.0f );
    }

    void physics_world::add_impulse( entt::entity entity, const glm::vec3& impulse )
    {
        if( const body_state* state = m_impl->find_dynamic( entity ) )
        {
            m_impl->jolt.bodies().AddImpulse( state->id, to_jolt( impulse ) );
        }
    }

    std::optional<ray_hit> physics_world::raycast( const glm::vec3& origin, const glm::vec3& direction, float max_distance,
                                                   const query_filter& filter ) const
    {
        const JPH::RRayCast ray{ to_jolt( origin ), to_jolt( direction * max_distance ) };
        JPH::RayCastResult hit;
        const query_layer_filter layers( filter.layers );
        const query_body_filter bodies( m_impl->ignored( filter.ignore ) );
        if( !m_impl->jolt.system().GetNarrowPhaseQueryNoLock().CastRay( ray, hit, {}, layers, bodies ) )
        {
            return std::nullopt;
        }
        const JPH::RVec3 point = ray.GetPointOnRay( hit.mFraction );
        ray_hit out{ .position = to_glm( JPH::Vec3( point ) ), .distance = hit.mFraction * max_distance };
        const JPH::BodyLockRead lock( m_impl->jolt.system().GetBodyLockInterfaceNoLock(), hit.mBodyID );
        if( lock.Succeeded() )
        {
            const JPH::Body& body = lock.GetBody();
            out.entity = entity_of( body.GetUserData() );
            out.normal = to_glm( body.GetWorldSpaceSurfaceNormal( hit.mSubShapeID2, point ) );
        }
        return out;
    }

    void physics_world::overlap( const shape& s, const scene::transform& pose, std::vector<entt::entity>& out, const query_filter& filter ) const
    {
        out.clear();
        const JPH::RefConst<JPH::Shape> query_shape = make_shape( s, pose.scale );
        if( query_shape == nullptr )
        {
            return;   // メッシュは問い合わせの形に使えない
        }
        std::vector<JPH::BodyID> ids;
        m_impl->jolt.overlapping( *query_shape, pose, overlap_targets::all, filter.layers, m_impl->ignored( filter.ignore ), ids );
        const JPH::BodyInterface& body_interface = m_impl->jolt.bodies();
        for( const JPH::BodyID id : ids )
        {
            out.push_back( entity_of( body_interface.GetUserData( id ) ) );
        }
    }

    std::optional<shape_hit> physics_world::cast( const shape& s, const scene::transform& start, const glm::vec3& displacement,
                                                  const query_filter& filter ) const
    {
        const JPH::RefConst<JPH::Shape> query_shape = make_shape( s, start.scale );
        if( query_shape == nullptr )
        {
            return std::nullopt;   // メッシュは問い合わせの形に使えない
        }
        const JPH::RShapeCast shape_cast( query_shape, JPH::Vec3::sOne(),
                                          JPH::RMat44::sRotationTranslation( to_jolt( start.rotation ), to_jolt( start.position ) ),
                                          to_jolt( displacement ) );
        JPH::ShapeCastSettings settings;
        settings.mReturnDeepestPoint = true;   // 初めから重なっているときも、押し出す向きを返す
        JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> collector;
        const query_layer_filter layers( filter.layers );
        const query_body_filter bodies( m_impl->ignored( filter.ignore ) );
        m_impl->jolt.system().GetNarrowPhaseQueryNoLock().CastShape( shape_cast, settings, JPH::RVec3::sZero(), collector, {}, layers, bodies );
        if( !collector.HadHit() )
        {
            return std::nullopt;
        }
        const JPH::ShapeCastResult& hit = collector.mHit;
        const JPH::Vec3 axis = hit.mPenetrationAxis;
        return shape_hit{ .entity = entity_of( m_impl->jolt.bodies().GetUserData( hit.mBodyID2 ) ),
                          .position = to_glm( JPH::Vec3( hit.mContactPointOn2 ) ),
                          .normal = axis.IsNearZero() ? glm::vec3( 0.0f ) : to_glm( -axis.Normalized() ),
                          .fraction = hit.mFraction };
    }

    const physics_statistics& physics_world::statistics() const
    {
        return m_impl->stats;
    }

    void physics_world::reset_statistics()
    {
        m_impl->stats = {};
    }

    const std::vector<contact_event>& physics_world::contact_events() const
    {
        return m_impl->events;
    }

    const std::vector<sensor_event>& physics_world::sensor_events() const
    {
        return m_impl->sensors.events();
    }

    std::span<const entt::entity> physics_world::sensor_overlaps( entt::entity sensor ) const
    {
        return m_impl->sensors.inside( sensor );
    }

    ground_state physics_world::character_ground( entt::entity entity ) const
    {
        const character_state* ch = m_impl->find_character( entity );
        return ch != nullptr ? to_ground_state( ch->character->GetGroundState() ) : ground_state::in_air;
    }

    std::optional<scene::transform> physics_world::body_pose( entt::entity entity ) const
    {
        if( const character_state* ch = m_impl->find_character( entity ) )
        {
            scene::transform pose = m_impl->pose_of( entity );
            pose.position = to_glm( JPH::Vec3( ch->character->GetPosition() ) );
            return pose;
        }
        const body_state* state = m_impl->find_body( entity );
        if( state == nullptr )
        {
            return std::nullopt;
        }
        JPH::RVec3 position;
        JPH::Quat rotation;
        m_impl->jolt.bodies().GetPositionAndRotation( state->id, position, rotation );
        return scene::transform{ .position = to_glm( JPH::Vec3( position ) ), .rotation = to_glm( rotation ), .scale = state->scale };
    }

    u32 physics_world::body_count() const
    {
        return m_impl->jolt.system().GetNumBodies();
    }

    u32 physics_world::active_body_count() const
    {
        return m_impl->jolt.system().GetNumActiveBodies( JPH::EBodyType::RigidBody );
    }

    void register_systems( scene::frame_schedule& schedule, physics_world& world )
    {
        schedule.add( scene::frame_stage::simulation, [ &world ]( const scene::frame_info& frame ) { world.update( frame.simulation ); } );
    }
}
