#include "world_impl.h"

#include <chrono>

// 1 フレームの流れ: 変化を反映する → 固定のステップを回す → 補間したトランスフォームを書き戻す

namespace ne::physics
{
    using namespace detail;

    namespace
    {
        using clock = std::chrono::steady_clock;
        double milliseconds( clock::duration d ) { return std::chrono::duration<double, std::milli>( d ).count(); }

        // 書き戻しの間、立てておく(record_move() が自分の patch を記録しないように)
        class writing_scope
        {
        public:
            explicit writing_scope( bool& flag ) : m_flag( flag ) { m_flag = true; }
            ~writing_scope() { m_flag = false; }
            writing_scope( const writing_scope& ) = delete;
            writing_scope& operator=( const writing_scope& ) = delete;

        private:
            bool& m_flag;
        };
    }

    void physics_world::impl::update( const scene::simulation_frame& frame )
    {
        events.clear();
        sensors.begin_update();
        const auto apply_start = clock::now();
        apply_changes();
        follow_parents();
        stats.apply_ms += milliseconds( clock::now() - apply_start );
        ++stats.updates;

        const float dt = static_cast<float>( frame.step );
        for( u32 i = 0; i < frame.steps; ++i )
        {
            step( dt, i, frame.steps );
        }
        if( frame.steps > 0 )
        {
            motion.finish_kinematic_targets();
        }

        const auto write_start = clock::now();
        write_back( frame.alpha );
        stats.write_ms += milliseconds( clock::now() - write_start );
    }

    void physics_world::impl::apply_changes()
    {
        apply_moves();
        bodies.collect_ready_meshes();
        body_store::batch added;
        for( const entt::entity e : bodies.take_pending() )
        {
            if( registry.valid( e ) )   // 破棄されたものの物体は、release_body で消す一覧に入っている
            {
                rebuild( e, added );
            }
        }
        bodies.destroy_removed();   // 作り直しで外した古い物体と、破棄されたものの物体(加える前に消して、上限に空きを作る)
        bodies.add( added );
    }

    void physics_world::impl::apply_moves()
    {
        for( const entt::entity e : moved )
        {
            if( !registry.valid( e ) )
            {
                continue;
            }
            if( registry.any_of<body_state, character_state>( e ) )   // 親を追うのは物体かキャラクターだけ(後片付けは on_destroy で)
            {
                parents.track( e );
            }
            if( character_state* ch = registry.try_get<character_state>( e ) )
            {
                characters.teleport( *ch, pose_of( e ).position );
            }
            if( body_state* state = registry.try_get<body_state>( e ) )
            {
                move_body( e, *state, pose_of( e ) );
            }
        }
        moved.clear();
    }

    // e の物体とキャラクターを消して作り直す
    void physics_world::impl::rebuild( entt::entity e, body_store::batch& added )
    {
        if( registry.all_of<body_state>( e ) )
        {
            registry.remove<body_state>( e );
        }
        const collider* c = registry.try_get<collider>( e );
        if( c != nullptr && c->sensor )
        {
            sensors.track( e );   // 物体は作らない(ステップごとに形の中を調べる。メッシュの形なら警告して何もしない)
        }
        else
        {
            sensors.forget( e );
            if( c != nullptr && registry.all_of<scene::transform>( e ) && bodies.create( e, added ) )
            {
                parents.track( e );
                motion.add( e, registry.get<body_state>( e ).kind );
            }
        }
        if( registry.all_of<character_state>( e ) )
        {
            registry.remove<character_state>( e );
        }
        if( registry.all_of<character_controller, scene::transform>( e ) )
        {
            characters.create( e );
            parents.track( e );
        }
    }

    void physics_world::impl::follow_parents()
    {
        for( const entt::entity e : parents.entities() )
        {
            body_state* state = registry.try_get<body_state>( e );
            if( state == nullptr || state->kind == body_kind::dynamic )
            {
                continue;
            }
            const scene::transform t = pose_of( e );
            if( t.position != state->current.position || t.rotation != state->current.rotation || t.scale != state->scale )
            {
                move_body( e, *state, t );
            }
        }
    }

    void physics_world::impl::move_body( entt::entity e, body_state& state, const scene::transform& t )
    {
        if( t.scale != state.scale )
        {
            bodies.mark( e );   // 形を作り直す
            return;
        }
        motion.move( e, state, t );
    }

    void physics_world::impl::step( float dt, u32 index, u32 count )
    {
        const auto simulate_start = clock::now();
        motion.move_kinematics( dt, index, count );
        characters.step( dt );
        jolt.step( dt, events );
        sensors.step();   // 動いた後のトランスフォームで、センサーの中を調べる

        const auto read_start = clock::now();
        stats.simulate_ms += milliseconds( read_start - simulate_start );
        motion.read_dynamic_bodies();
        stats.read_ms += milliseconds( clock::now() - read_start );
        ++stats.steps;
    }

    // 補間したトランスフォームを transform に書き戻す
    void physics_world::impl::write_back( float alpha )
    {
        const writing_scope scope( writing );
        u64 written = 0;
        const auto write = [ & ]( entt::entity e, const glm::vec3& position, const std::optional<glm::quat>& rotation ) {
            if( parents.write_world_pose( e, position, rotation ) )
            {
                ++written;
            }
        };
        for( const entt::entity e : motion.moving() )
        {
            const body_state& state = registry.get<body_state>( e );
            const scene::transform pose = scene::interpolate( state.previous, state.current, alpha );
            write( e, pose.position, pose.rotation );
        }
        for( auto [ e, state ] : registry.view<character_state>().each() )
        {
            const glm::vec3 position = glm::mix( state.previous, state.current, alpha );
            write( e, position, std::nullopt );
            state.written = position;
        }
        for( const entt::entity e : motion.settled() )
        {
            if( const body_state* state = registry.try_get<body_state>( e ) )
            {
                write( e, state->current.position, state->current.rotation );
            }
        }
        // 眠っている dynamic の子: 親が動いても、ワールドのトランスフォームを保つ
        for( const entt::entity e : parents.entities() )
        {
            const body_state* state = registry.try_get<body_state>( e );
            if( state != nullptr && state->kind == body_kind::dynamic && !motion.is_moving( e ) )
            {
                write( e, state->current.position, state->current.rotation );
            }
        }
        motion.clear_settled();
        stats.written += written;
    }
}
