#include "ne/anim/spring_bones.h"

#include "anim/pose_access.h"

#include "anim/component_registration.h"
#include "ne/anim/components.h"
#include "ne/core/log.h"
#include "ne/job/job.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/entity_set.h"
#include "ne/scene/hierarchy.h"
#include "ne/scene/scene.h"

#include <entt/entity/registry.hpp>
#include <entt/signal/sigh.hpp>

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>

namespace ne::anim
{
    namespace
    {
        constexpr float epsilon = 1e-6f;

        // 当たりの「押し出す → ボーンの長さに戻す」のくり返しの数。長さに戻すと球の中へ戻ることがあり、2 つの条件(付けルートからの
        // 距離がボーンの長さ、collider の外)を交互に満たす射影で交わる所へ近づける。tests/runtime/secondary_animation_tests.cpp の
        // 「collider の外へ押し出す」(hit_radius 5 cm)での最大の食い込み: 1 回(VRM と同じ)は collider の球そのものに入る、
        // 3 回 11 mm、4 回 4.4 mm(hit_radius の 1 割ほど)、8 回 0.2 mm。4 回にした
        constexpr int collision_passes = 4;

        // 揺らすジョイント1つ(スケルトンの番号の順に並ぶ)
        struct spring_joint
        {
            u32 joint = 0;
            u32 chain = 0;
            glm::vec3 tail_local = glm::vec3( 0.0f );   // ボーンの先端(ジョイントから見た位置。次のジョイントの初期の移動か、仮の先端)
            glm::vec3 tail = glm::vec3( 0.0f );         // 先のワールドの位置
            glm::vec3 previous_tail = glm::vec3( 0.0f );
        };

        // 番号に直した collider
        struct resolved_collider
        {
            u32 joint = 0;
            spring_shape shape;
        };

        // 揺らすジョイントと collider の並び(名前のまま)。これが変わったときだけ状態を作り直す(強さなどの値は毎ステップ読む)
        struct spring_structure
        {
            std::vector<std::vector<std::string>> joints;   // 鎖ごと
            std::vector<std::vector<u32>> chain_colliders;   // 鎖ごと
            std::vector<spring_collider> colliders;

            bool operator==( const spring_structure& ) const = default;

            static spring_structure of( const spring_bones& settings )
            {
                spring_structure s;
                for( const spring_chain& chain : settings.chains )
                {
                    s.joints.push_back( chain.joints );
                    s.chain_colliders.push_back( chain.colliders );
                }
                s.colliders = settings.colliders;
                return s;
            }
        };

        // 揺れものの計算の状態(spring_bone_world が付けて書く。保存しない)
        struct spring_bone_state
        {
            spring_structure structure;   // 作ったときの並び
            guid skeleton_id;
            std::vector<spring_joint> joints;
            std::vector<i32> spring_of_joint;              // ジョイントの番号 → joints の番号(揺らさなければ -1)
            std::vector<resolved_collider> colliders;
            std::vector<std::vector<u32>> chain_colliders;  // 鎖ごとの当たる colliders の番号
            glm::mat4 world = glm::mat4( 1.0f );            // 前の update() のエンティティのワールドの行列
            float accumulator = 0.0f;                       // まだ進めていない時間
            bool initialized = false;                       // 先の位置が入っているか
        };

        // a の向きを b の向きにする最小の回転(どちらも長さ 1)
        glm::quat rotation_between( const glm::vec3& a, const glm::vec3& b ) noexcept
        {
            const float d = glm::dot( a, b );
            if( d >= 1.0f - 1e-6f )
            {
                return glm::quat( 1.0f, 0.0f, 0.0f, 0.0f );
            }
            if( d <= -1.0f + 1e-6f )
            {
                glm::vec3 axis = glm::cross( glm::vec3( 1.0f, 0.0f, 0.0f ), a );
                if( glm::dot( axis, axis ) < 1e-6f )
                {
                    axis = glm::cross( glm::vec3( 0.0f, 1.0f, 0.0f ), a );
                }
                return glm::angleAxis( glm::pi<float>(), glm::normalize( axis ) );
            }
            const glm::vec3 c = glm::cross( a, b );
            return glm::normalize( glm::quat( 1.0f + d, c.x, c.y, c.z ) );
        }

        glm::vec3 transform_point( const glm::mat4& m, const glm::vec3& p ) noexcept
        {
            return glm::vec3( m * glm::vec4( p, 1.0f ) );
        }

        // 線分 a-b の、p に一番近い点
        glm::vec3 closest_on_segment( const glm::vec3& a, const glm::vec3& b, const glm::vec3& p ) noexcept
        {
            const glm::vec3 ab = b - a;
            const float length2 = glm::dot( ab, ab );
            const float t = length2 > epsilon ? std::clamp( glm::dot( p - a, ab ) / length2, 0.0f, 1.0f ) : 0.0f;
            return a + ab * t;
        }

        // 中心 center、半径 radius の球の外へ出す
        void push_out( glm::vec3& point, const glm::vec3& center, float radius ) noexcept
        {
            const glm::vec3 d = point - center;
            const float length2 = glm::dot( d, d );
            if( length2 < radius * radius && length2 > epsilon * epsilon )
            {
                point = center + d * ( radius / std::sqrt( length2 ) );
            }
        }

        // 2 つのワールドの行列の間(t = 0 で a、1 で b)。位置と拡大は線形、回転は球面線形
        glm::mat4 interpolate( const glm::mat4& a, const glm::mat4& b, float t ) noexcept
        {
            const scene::transform x = scene::decompose( a );
            const scene::transform y = scene::decompose( b );
            return scene::transform{ .position = glm::mix( x.position, y.position, t ),
                                     .rotation = glm::slerp( x.rotation, y.rotation, t ),
                                     .scale = glm::mix( x.scale, y.scale, t ) }
                .matrix();
        }

        // 鎖のジョイントの番号を名前から求める(1 つなら最初の子をたどる)。親子になっていなければ空
        std::vector<u32> resolve_chain( const skeleton& skel, const spring_chain& chain, u32 chain_index )
        {
            std::vector<u32> joints;
            for( const std::string& name : chain.joints )
            {
                const i32 j = skel.find_joint( name );
                if( j < 0 )
                {
                    log_warning( "揺れもの: 鎖 {} のジョイント {} がスケルトンにありません", chain_index, name );
                    return {};
                }
                joints.push_back( static_cast<u32>( j ) );
            }
            if( joints.size() == 1 )
            {
                for( u32 current = joints[ 0 ];; )
                {
                    const auto child = std::find( skel.parents.begin(), skel.parents.end(), static_cast<i32>( current ) );
                    if( child == skel.parents.end() )
                    {
                        break;
                    }
                    current = static_cast<u32>( child - skel.parents.begin() );
                    joints.push_back( current );
                }
            }
            for( std::size_t i = 1; i < joints.size(); ++i )
            {
                if( skel.parents[ joints[ i ] ] != static_cast<i32>( joints[ i - 1 ] ) )
                {
                    log_warning( "揺れもの: 鎖 {} の {} は {} の子ではありません", chain_index, skel.names[ joints[ i ] ], skel.names[ joints[ i - 1 ] ] );
                    return {};
                }
            }
            return joints;
        }

        // 設定とスケルトンから状態を作る(先の位置は initialized = false で、次の計算で入れる)
        spring_bone_state make_state( const spring_bones& settings, const skeleton& skel )
        {
            spring_bone_state state;
            state.structure = spring_structure::of( settings );
            state.skeleton_id = skel.id;
            state.spring_of_joint.assign( skel.joint_count(), -1 );

            // collider(ジョイントが無いものは外し、番号を詰める)
            std::vector<i32> collider_index( settings.colliders.size(), -1 );
            for( std::size_t c = 0; c < settings.colliders.size(); ++c )
            {
                const i32 j = skel.find_joint( settings.colliders[ c ].joint );
                if( j < 0 )
                {
                    log_warning( "揺れもの: collider {} のジョイント {} がスケルトンにありません", c, settings.colliders[ c ].joint );
                    continue;
                }
                collider_index[ c ] = static_cast<i32>( state.colliders.size() );
                state.colliders.push_back( { static_cast<u32>( j ), settings.colliders[ c ].shape } );
            }

            for( u32 c = 0; c < settings.chains.size(); ++c )
            {
                const spring_chain& chain = settings.chains[ c ];
                std::vector<u32>& hits = state.chain_colliders.emplace_back();
                if( chain.colliders.empty() )
                {
                    for( u32 i = 0; i < state.colliders.size(); ++i )
                    {
                        hits.push_back( i );
                    }
                }
                for( const u32 index : chain.colliders )
                {
                    if( index < collider_index.size() && collider_index[ index ] >= 0 )
                    {
                        hits.push_back( static_cast<u32>( collider_index[ index ] ) );
                    }
                }
                const std::vector<u32> joints = resolve_chain( skel, chain, c );
                for( std::size_t i = 0; i < joints.size(); ++i )
                {
                    const u32 j = joints[ i ];
                    if( state.spring_of_joint[ j ] >= 0 )
                    {
                        log_warning( "揺れもの: ジョイント {} が2つの鎖にあります(後の鎖では揺らしません)", skel.names[ j ] );
                        continue;
                    }
                    const glm::vec3 tail = i + 1 < joints.size() ? skel.rest[ joints[ i + 1 ] ].translation : skel.rest[ j ].translation;
                    if( glm::dot( tail, tail ) < epsilon * epsilon )
                    {
                        continue;   // 長さの無いボーンは向きが決まらない
                    }
                    state.spring_of_joint[ j ] = static_cast<i32>( state.joints.size() );
                    state.joints.push_back( { .joint = j, .chain = c, .tail_local = tail } );
                }
            }
            // スケルトンの順(親が先)に並べ直す(鎖をまたいでも親から子へ求められるように)
            std::sort( state.joints.begin(), state.joints.end(), []( const spring_joint& a, const spring_joint& b ) { return a.joint < b.joint; } );
            for( std::size_t i = 0; i < state.joints.size(); ++i )
            {
                state.spring_of_joint[ state.joints[ i ].joint ] = static_cast<i32>( i );
            }
            return state;
        }

        // スレッドごとの作業領域
        struct spring_scratch
        {
            std::vector<glm::mat4> local;    // ジョイントごとの親から見た行列(アニメーションのポーズ)
            std::vector<glm::mat4> posed;    // 揺らした後のモデル空間の行列
        };

        // 1 つのエンティティを揺らす(並列に呼ばれる。コンポーネントの中身だけを書く)
        class spring_solver
        {
        public:
            spring_solver( const spring_bones& settings, const skeleton& skel, spring_bone_state& state, detail::pose_data& p, spring_scratch& work )
                : m_settings( settings ), m_skeleton( skel ), m_state( state ), m_pose( p ), m_work( work )
            {
            }

            // 時間を進めてポーズを書き直す。進めた固定ステップの数を返す
            u32 run( const glm::mat4& world, float delta_time )
            {
                compute_locals();
                if( !m_state.initialized || glm::length( glm::vec3( world[ 3 ] ) - glm::vec3( m_state.world[ 3 ] ) ) > m_settings.reset_distance )
                {
                    reset( world );
                }
                m_state.accumulator += delta_time;
                u32 steps = static_cast<u32>( m_state.accumulator / spring_bone_world::step );
                if( steps > spring_bone_world::max_steps )
                {
                    steps = spring_bone_world::max_steps;
                    m_state.accumulator = 0.0f;
                }
                else
                {
                    m_state.accumulator -= static_cast<float>( steps ) * spring_bone_world::step;
                }

                const glm::mat4 previous = m_state.world;
                if( steps == 0 )
                {
                    solve( world, false );   // 進めずに、前の先端の位置でポーズを直す
                }
                for( u32 s = 1; s <= steps; ++s )
                {
                    solve( s == steps ? world : interpolate( previous, world, static_cast<float>( s ) / static_cast<float>( steps ) ), true );
                }
                m_state.world = world;

                std::copy( m_work.posed.begin(), m_work.posed.end(), m_pose.model.begin() );
                skin_matrices( m_skeleton, m_pose.model, m_pose.skin );
                return steps;
            }

        private:
            // アニメーションのポーズの、ジョイントごとの親から見た行列(animation_world が pose::local に書いたもの)
            void compute_locals()
            {
                const u32 count = m_skeleton.joint_count();
                m_work.local.resize( count );
                m_work.posed.resize( count );
                for( u32 j = 0; j < count; ++j )
                {
                    m_work.local[ j ] = m_pose.local[ j ].matrix();
                }
            }

            // 先の位置をアニメーションのポーズに合わせる
            void reset( const glm::mat4& world )
            {
                for( spring_joint& sj : m_state.joints )
                {
                    sj.tail = transform_point( world * m_pose.model[ sj.joint ], sj.tail_local );
                    sj.previous_tail = sj.tail;
                }
                m_state.world = world;
                m_state.accumulator = 0.0f;
                m_state.initialized = true;
            }

            // 親から子へ行列を求め、揺らすジョイントでは(simulate なら 1 ステップ進めて)先の位置へ向きを直す
            void solve( const glm::mat4& world, bool simulate )
            {
                const glm::mat4 inverse_world = glm::inverse( world );
                for( u32 j = 0; j < m_skeleton.joint_count(); ++j )
                {
                    const i32 parent = m_skeleton.parents[ j ];
                    glm::mat4& m = m_work.posed[ j ];
                    m = parent == no_parent ? m_work.local[ j ] : m_work.posed[ parent ] * m_work.local[ j ];
                    const i32 index = m_state.spring_of_joint[ j ];
                    if( index < 0 )
                    {
                        continue;
                    }
                    spring_joint& sj = m_state.joints[ static_cast<std::size_t>( index ) ];
                    const glm::vec3 head = glm::vec3( m[ 3 ] );
                    const glm::vec3 animated_tail = transform_point( m, sj.tail_local );
                    if( simulate )
                    {
                        advance( sj, world, transform_point( world, head ), transform_point( world, animated_tail ) );
                    }
                    swing( m, head, animated_tail, transform_point( inverse_world, sj.tail ) );
                }
            }

            // 先を 1 ステップ進める(ワールド)
            void advance( spring_joint& sj, const glm::mat4& world, const glm::vec3& head, const glm::vec3& animated_tail )
            {
                const spring_chain& chain = m_settings.chains[ sj.chain ];
                const glm::vec3 bone = animated_tail - head;
                const float length = glm::length( bone );
                if( length < epsilon )
                {
                    return;
                }
                const float dt = spring_bone_world::step;
                glm::vec3 next = sj.tail + ( sj.tail - sj.previous_tail ) * ( 1.0f - std::clamp( chain.drag, 0.0f, 1.0f ) ) +
                                 bone / length * ( chain.stiffness * dt ) + chain.gravity_dir * ( chain.gravity_power * dt );
                next = keep_length( head, next, length, bone / length );
                // 押し出すと長さが変わり、長さに戻すとまた入ることがあるので、数回くり返す(VRM は 1 回)
                for( int pass = 0; pass < collision_passes && !m_state.chain_colliders[ sj.chain ].empty(); ++pass )
                {
                    for( const u32 c : m_state.chain_colliders[ sj.chain ] )
                    {
                        collide( m_state.colliders[ c ], world, chain.hit_radius, next );
                    }
                    next = keep_length( head, next, length, bone / length );
                }
                sj.previous_tail = sj.tail;
                sj.tail = next;
            }

            static glm::vec3 keep_length( const glm::vec3& head, const glm::vec3& tail, float length, const glm::vec3& fallback ) noexcept
            {
                const glm::vec3 d = tail - head;
                const float current = glm::length( d );
                return head + ( current > epsilon ? d / current : fallback ) * length;
            }

            void collide( const resolved_collider& collider, const glm::mat4& world, float hit_radius, glm::vec3& tail ) const
            {
                const glm::mat4 joint = world * m_pose.model[ collider.joint ];   // collider はアニメーションのポーズに付く
                if( const auto* sphere = std::get_if<spring_sphere>( &collider.shape ) )
                {
                    push_out( tail, transform_point( joint, sphere->offset ), sphere->radius + hit_radius );
                }
                else if( const auto* capsule = std::get_if<spring_capsule>( &collider.shape ) )
                {
                    const glm::vec3 a = transform_point( joint, capsule->offset );
                    const glm::vec3 b = transform_point( joint, capsule->tail );
                    push_out( tail, closest_on_segment( a, b, tail ), capsule->radius + hit_radius );
                }
            }

            // ジョイントの行列 m を、head の周りに回して、アニメーションの先 from の向きを先 to の向きにする(モデル空間)
            static void swing( glm::mat4& m, const glm::vec3& head, const glm::vec3& from, const glm::vec3& to ) noexcept
            {
                const glm::vec3 a = from - head;
                const glm::vec3 b = to - head;
                const float la = glm::length( a );
                const float lb = glm::length( b );
                if( la < epsilon || lb < epsilon )
                {
                    return;
                }
                const glm::mat3 r = glm::mat3_cast( rotation_between( a / la, b / lb ) );
                const glm::mat3 basis = r * glm::mat3( m );
                m = glm::mat4( basis );
                m[ 3 ] = glm::vec4( head, 1.0f );
            }

            const spring_bones& m_settings;
            const skeleton& m_skeleton;
            spring_bone_state& m_state;
            detail::pose_data& m_pose;
            spring_scratch& m_work;
        };
    }

    struct spring_bone_world::impl
    {
        struct work_item
        {
            const spring_bones* settings;
            const skeleton* skel;
            spring_bone_state* state;
            detail::pose_data* pose_out;
            glm::mat4 world;
        };

        impl( scene::scene& world, job::scheduler& scheduler ) : registry( world.registry() ), jobs( scheduler ), scratch( scheduler.thread_count() )
        {
            connections.emplace_back( registry.on_construct<spring_bones>().connect<&impl::record_change>( *this ) );
            connections.emplace_back( registry.on_update<spring_bones>().connect<&impl::record_change>( *this ) );
        }

        ~impl()
        {
            connections.clear();
            registry.clear<spring_bone_state>();
        }

        // 記録だけ(apply_changes() で反映する)
        void record_change( entt::registry&, entt::entity entity ) { changed.add( entity ); }

        // 付けた・直した spring_bones のうち、ジョイントか collider の並びが変わったものと、spring_bones の無くなったエンティティの状態を外す
        // (値だけが変わったものは状態を残す。揺れは続き、次のステップから新しい値で進む)
        void apply_changes()
        {
            for( const entt::entity e : changed )
            {
                const spring_bone_state* state = registry.valid( e ) ? registry.try_get<spring_bone_state>( e ) : nullptr;
                const spring_bones* settings = state ? registry.try_get<spring_bones>( e ) : nullptr;
                if( settings && state->structure != spring_structure::of( *settings ) )
                {
                    registry.remove<spring_bone_state>( e );
                }
            }
            changed.clear();
            // 走査中の実体からは外してよい(EnTT の view は後ろから回る)
            for( const entt::entity e : registry.view<spring_bone_state>( entt::exclude<spring_bones> ) )
            {
                registry.remove<spring_bone_state>( e );
            }
        }

        // 揺らすエンティティを集める(ゲームスレッド。状態を付けてから指す)
        void collect_work()
        {
            entities.clear();
            for( const auto [ e, settings, a, p ] : registry.view<const spring_bones, const animator, const pose>().each() )
            {
                const skeleton* skel = a.skeleton.get();
                if( skel == nullptr || p.local().size() != skel->joint_count() || p.model().size() != skel->joint_count() ||
                    p.skin().size() != skel->skin_joint_count() )
                {
                    continue;
                }
                const spring_bone_state* state = registry.try_get<spring_bone_state>( e );
                if( state == nullptr || state->skeleton_id != skel->id )
                {
                    registry.emplace_or_replace<spring_bone_state>( e, make_state( settings, *skel ) );
                }
                entities.push_back( e );
            }
            work.clear();
            for( const entt::entity e : entities )
            {
                spring_bone_state& state = registry.get<spring_bone_state>( e );
                if( state.joints.empty() )
                {
                    continue;
                }
                work.push_back( { .settings = &registry.get<spring_bones>( e ),
                                  .skel = registry.get<animator>( e ).skeleton.get(),
                                  .state = &state,
                                  .pose_out = &detail::pose_access::data( registry, e ),
                                  .world = scene::world_matrix( registry, e ) } );
            }
        }

        entt::registry& registry;
        job::scheduler& jobs;
        std::vector<spring_scratch> scratch;   // スレッドごと
        std::vector<entt::entity> entities;
        std::vector<work_item> work;
        scene::change_set changed;   // spring_bones を付けた・patch した
        spring_bone_statistics statistics;
        std::vector<entt::scoped_connection> connections;   // 最後に宣言する(先に外れる)
    };

    spring_bone_world::spring_bone_world( scene::scene& world, job::scheduler& jobs ) : m_impl( std::make_unique<impl>( world, jobs ) ) {}

    spring_bone_world::~spring_bone_world() = default;

    const spring_bone_statistics& spring_bone_world::statistics() const noexcept
    {
        return m_impl->statistics;
    }

    void spring_bone_world::update( float delta_time )
    {
        const auto start = std::chrono::steady_clock::now();
        delta_time = std::max( delta_time, 0.0f );
        impl& w = *m_impl;
        w.apply_changes();
        w.collect_work();

        std::atomic<u32> steps = 0;
        w.jobs.parallel_for( static_cast<u32>( w.work.size() ), 4, [ & ]( job::range items, u32 thread_index ) {
            spring_scratch& scratch = w.scratch[ thread_index ];
            for( u32 i = items.begin; i < items.end; ++i )
            {
                const impl::work_item& item = w.work[ i ];
                const u32 done = spring_solver( *item.settings, *item.skel, *item.state, *item.pose_out, scratch ).run( item.world, delta_time );
                steps.fetch_add( done, std::memory_order_relaxed );
            }
        } );

        w.statistics.entities = static_cast<u32>( w.work.size() );
        w.statistics.joints = 0;
        for( const impl::work_item& item : w.work )
        {
            w.statistics.joints += static_cast<u32>( item.state->joints.size() );
        }
        w.statistics.steps = steps.load();
        w.statistics.update_ms = std::chrono::duration<double, std::milli>( std::chrono::steady_clock::now() - start ).count();
    }

    void detail::register_spring_bone_components( scene::component_registry& components )
    {
        reflect::type_registry& types = components.types();
        types.structure<spring_chain>( "spring_chain" )
            .field<&spring_chain::joints>( "joints" )
            .field<&spring_chain::stiffness>( "stiffness" )
            .field<&spring_chain::drag>( "drag" )
            .field<&spring_chain::gravity_power>( "gravity_power" )
            .field<&spring_chain::gravity_dir>( "gravity_dir" )
            .field<&spring_chain::hit_radius>( "hit_radius" )
            .field<&spring_chain::colliders>( "colliders" );
        types.structure<spring_sphere>( "spring_sphere" ).field<&spring_sphere::offset>( "offset" ).field<&spring_sphere::radius>( "radius" );
        types.structure<spring_capsule>( "spring_capsule" )
            .field<&spring_capsule::offset>( "offset" )
            .field<&spring_capsule::tail>( "tail" )
            .field<&spring_capsule::radius>( "radius" );
        types.structure<spring_collider>( "spring_collider" ).field<&spring_collider::joint>( "joint" ).field<&spring_collider::shape>( "shape" );
        components.component<spring_bones>( "spring_bones" )
            .field<&spring_bones::chains>( "chains" )
            .field<&spring_bones::colliders>( "colliders" )
            .field<&spring_bones::reset_distance>( "reset_distance" );
    }
}
