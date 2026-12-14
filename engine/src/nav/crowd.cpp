#include "ne/nav/crowd.h"

#include "ne/job/job.h"
#include "ne/nav/components.h"
#include "ne/physics/components.h"
#include "ne/scene/components.h"

#include "detour.h"
#include "orca.h"

#include <entt/entity/registry.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>

namespace ne::nav
{
    namespace
    {
        // off-mesh link を渡っている間
        struct link_traversal
        {
            link_kind kind = link_kind::jump;
            glm::vec3 from = glm::vec3( 0.0f );
            glm::vec3 to = glm::vec3( 0.0f );
            float elapsed = 0.0f;
            float duration = 0.0f;
        };

        // 渡り始める(梯子は歩く速さの半分。短くても 0.25 秒)
        link_traversal start_link( const glm::vec3& from, const glm::vec3& to, link_kind kind, float walk_speed ) noexcept
        {
            const float speed = std::max( walk_speed * ( kind == link_kind::climb ? 0.5f : 1.0f ), 0.1f );
            return { .kind = kind, .from = from, .to = to, .elapsed = 0.0f, .duration = std::max( 0.25f, glm::distance( from, to ) / speed ) };
        }

        // delta_time 進めた位置。渡り終えたら finished を true に
        glm::vec3 advance_link( link_traversal& link, float delta_time, bool& finished ) noexcept
        {
            link.elapsed += delta_time;
            const float t = std::min( link.elapsed / link.duration, 1.0f );
            finished = t >= 1.0f;
            return link_point( link.from, link.to, link.kind, t );
        }

        // crowd だけが使う、エージェントごとの状態(保存しない)
        struct crowd_agent
        {
            dtPolyRef polygon = 0;   // 今いる多角形(0 なら探し直す)
            u64 requested = 0;       // set_destination()・stop() が付けた順の番号(registry ごと)
            u64 seen_request = 0;    // 最後に受け取った requested
            u64 waiting = 0;         // 経路を探す順番(0 なら待っていない)
            float replan_in = 0.0f;  // 探し直すまでの秒
            bool complete = false;   // 今の経路が目的地まで届く
            std::optional<link_traversal> traversing;
        };

        // prefer() の結果(エージェントと同じ順)
        struct preferred_motion
        {
            std::span<const orca::agent> bodies;   // 位置・今の速度・進みたい速度
            std::span<const float> heights;
        };

        bool link_ahead( const nav_agent_state& state ) noexcept { return !state.path.empty() && state.path.front().link.has_value(); }

        constexpr float epsilon = 1e-5f;

        constexpr float obstacle_priority = 1e6f;   // 障害物は譲らない

        glm::vec2 xz( const glm::vec3& v ) noexcept { return { v.x, v.z }; }

        // 頼んだ順の番号(set_destination()・stop() と、探し直しの順番)。registry ごとに 1 つ(registry.ctx())
        struct request_counter
        {
            u64 next = 1;
        };
        u64 next_order( entt::registry& registry ) { return registry.ctx().emplace<request_counter>().next++; }

        u64 cell_key( i32 x, i32 z ) noexcept { return ( static_cast<u64>( static_cast<u32>( x ) ) << 32 ) | static_cast<u32>( z ); }
    }

    // --- 目的地 ---

    void set_destination( entt::registry& registry, entt::entity agent, const glm::vec3& destination )
    {
        nav_agent_state& state = registry.get_or_emplace<nav_agent_state>( agent );
        state.destination = destination;
        state.status = agent_status::waiting;
        registry.get_or_emplace<crowd_agent>( agent ).requested = next_order( registry );
    }

    void stop( entt::registry& registry, entt::entity agent )
    {
        if( nav_agent_state* state = registry.try_get<nav_agent_state>( agent ) )
        {
            state->status = agent_status::idle;
            state->path.clear();
            registry.get_or_emplace<crowd_agent>( agent ).requested = next_order( registry );
        }
    }

    agent_status status_of( const entt::registry& registry, entt::entity agent ) noexcept
    {
        const nav_agent_state* state = registry.try_get<nav_agent_state>( agent );
        return state != nullptr ? state->status : agent_status::idle;
    }

    // --- crowd ---

    struct crowd::impl
    {
        struct query_deleter
        {
            void operator()( dtNavMeshQuery* q ) const noexcept { dtFreeNavMeshQuery( q ); }
        };

        explicit impl( const crowd_desc& d ) : desc( d ), filter( d.filter ) {}

        crowd_desc desc;
        area_filter filter;
        crowd_statistics stats;
        const nav_mesh* mesh = nullptr;
        std::optional<nav_query> paths;
        std::unique_ptr<dtNavMeshQuery, query_deleter> detour;
        // 1 回の update() の作業場所(領域は使い回す)
        std::vector<entt::entity> entities;    // receive(): 動かすエージェント
        std::vector<orca::agent> movers;       // prefer(): エージェントの進みたい速度(entities と同じ順)
        std::vector<float> mover_heights;
        std::vector<orca::agent> everyone;     // avoid_collisions(): エージェントの後ろに障害物
        std::vector<float> heights;            // everyone の Y(高さの違うものは避けない)
        std::vector<glm::vec2> chosen;         // avoid_collisions(): ぶつからない速度(entities と同じ順)
        std::vector<std::pair<u64, u32>> cells;   // 格子の番号とエージェントの番号(番号の順)
        std::vector<std::pair<u64, entt::entity>> searches;
        std::vector<dtPolyRef> visited = std::vector<dtPolyRef>( 16 );
        float max_radius = 0.0f;   // 近くを探す距離に足す(大きな障害物)
        float cell_size = 1.0f;    // 格子の 1 辺(近くを探す距離以上)

        void use_mesh( entt::registry& registry, const nav_mesh* next )
        {
            mesh = next;
            paths.emplace( *next );
            detour.reset( dtAllocNavMeshQuery() );
            detour->init( next->internals().mesh.get(), 512 );
            for( auto [ e, internal ] : registry.view<crowd_agent>().each() )   // 前の NavMesh の多角形と経路は使えない
            {
                internal.polygon = 0;
                const nav_agent_state* state = registry.try_get<nav_agent_state>( e );
                internal.waiting = state != nullptr && state->status != agent_status::idle ? next_order( registry ) : 0;
            }
        }

        dtPolyRef locate( glm::vec3& position ) const
        {
            const agent_type& a = mesh->agent();
            const glm::vec3 extent( std::max( a.radius * 2.0f, 0.5f ), std::max( a.height, 1.0f ), std::max( a.radius * 2.0f, 0.5f ) );
            dtPolyRef ref = 0;
            glm::vec3 nearest = position;
            if( dtStatusFailed( detour->findNearestPoly( &position.x, &extent.x, &filter, &ref, &nearest.x ) ) || ref == 0 )
            {
                return 0;
            }
            position = nearest;
            return ref;
        }

        // エージェント i の、ぶつからない速度で preferred に一番近いもの
        glm::vec2 avoid( u32 i, float delta_time, std::vector<u32>& neighbors, orca::workspace& work ) const
        {
            const orca::agent& self = everyone[ i ];
            // 近くのもの(格子の 3 × 3。近い順に max_neighbors まで)
            neighbors.clear();
            const float range = desc.neighbor_radius + max_radius;
            const i32 cx = static_cast<i32>( std::floor( self.position.x / cell_size ) );
            const i32 cz = static_cast<i32>( std::floor( self.position.y / cell_size ) );
            for( i32 z = cz - 1; z <= cz + 1; ++z )
            {
                for( i32 x = cx - 1; x <= cx + 1; ++x )
                {
                    const u64 key = cell_key( x, z );
                    auto it = std::lower_bound( cells.begin(), cells.end(), std::pair<u64, u32>( key, 0 ) );
                    for( ; it != cells.end() && it->first == key; ++it )
                    {
                        const glm::vec2 d = everyone[ it->second ].position - self.position;
                        if( it->second != i && glm::dot( d, d ) < range * range && std::abs( heights[ it->second ] - heights[ i ] ) < mesh->agent().height )
                        {
                            neighbors.push_back( it->second );
                        }
                    }
                }
            }
            const auto distance2 = [ & ]( u32 n ) {
                const glm::vec2 d = everyone[ n ].position - self.position;
                return glm::dot( d, d );
            };
            if( neighbors.size() > desc.max_neighbors )
            {
                std::ranges::nth_element( neighbors, neighbors.begin() + desc.max_neighbors, {}, distance2 );
                neighbors.resize( desc.max_neighbors );
            }
            return orca::solve( self, everyone, neighbors, desc.time_horizon, delta_time, work );
        }

        // 1. 受け取る: 目的地が変わった・探し直す時が来たものを待たせる。多角形を探す
        std::span<const entt::entity> receive( entt::registry& registry, float delta_time )
        {
            entities.clear();
            for( const entt::entity e : registry.view<nav_agent, scene::transform>() )
            {
                entities.push_back( e );
            }
            stats.agents = static_cast<u32>( entities.size() );
            for( const entt::entity e : entities )
            {
                nav_agent_state& state = registry.get_or_emplace<nav_agent_state>( e );
                crowd_agent& internal = registry.get_or_emplace<crowd_agent>( e );
                if( internal.requested != internal.seen_request )
                {
                    internal.seen_request = internal.requested;
                    internal.waiting = state.status == agent_status::idle ? 0 : internal.requested;   // 頼んだ順
                    state.path.clear();
                }
                if( state.status == agent_status::moving && !internal.traversing && ( internal.replan_in -= delta_time ) <= 0.0f && internal.waiting == 0 )
                {
                    internal.waiting = next_order( registry );   // 進みながら探し直す(今の経路は使い続ける)
                }
                if( !internal.traversing && ( internal.polygon == 0 || registry.all_of<physics::character_controller>( e ) ) )   // 物理が動かしたものは毎回
                {
                    glm::vec3 p = registry.get<scene::transform>( e ).position;
                    internal.polygon = locate( p );
                }
            }
            return entities;
        }

        // 2. 経路(待った順に、1 回の上限まで)
        void plan( entt::registry& registry, std::span<const entt::entity> agents )
        {
            searches.clear();
            for( const entt::entity e : agents )
            {
                if( const crowd_agent& internal = registry.get<crowd_agent>( e ); internal.waiting != 0 && !internal.traversing )   // 渡り終えてから
                {
                    searches.emplace_back( internal.waiting, e );
                }
            }
            std::ranges::sort( searches );
            const std::size_t budget = std::min<std::size_t>( searches.size(), desc.path_searches_per_update );
            for( std::size_t s = 0; s < budget; ++s )
            {
                const entt::entity e = searches[ s ].second;
                nav_agent_state& state = registry.get<nav_agent_state>( e );
                crowd_agent& internal = registry.get<crowd_agent>( e );
                internal.waiting = 0;
                internal.replan_in = desc.replan_interval;
                const nav_path found = paths->find_path( registry.get<scene::transform>( e ).position, state.destination, desc.filter );
                if( !found.found() )
                {
                    state.status = agent_status::unreachable;
                    state.path.clear();
                    continue;
                }
                state.path.clear();   // 始点は今いる所
                for( std::size_t c = 1; c < found.points.size(); ++c )
                {
                    state.path.push_back( { .position = found.points[ c ] } );
                }
                for( const path_link& l : found.links )   // 角 c から c + 1 へ渡る: 着く角は path の c
                {
                    if( l.corner < state.path.size() )
                    {
                        state.path[ l.corner ].link = l.kind;
                    }
                }
                if( state.path.empty() )
                {
                    state.path.push_back( { .position = found.points.back() } );
                }
                internal.complete = found.complete;
                state.status = agent_status::moving;   // 着いた後に押されて離れたものも戻る
            }
            stats.path_searches = static_cast<u32>( budget );
            stats.waiting = static_cast<u32>( searches.size() - budget );
        }

        // 3. 進みたい速度
        preferred_motion prefer( entt::registry& registry, std::span<const entt::entity> agents, float delta_time )
        {
            const float radius = mesh->agent().radius;
            movers.resize( agents.size() );
            mover_heights.resize( agents.size() );
            for( std::size_t i = 0; i < agents.size(); ++i )
            {
                const entt::entity e = agents[ i ];
                const nav_agent& agent = registry.get<nav_agent>( e );
                nav_agent_state& state = registry.get<nav_agent_state>( e );
                const glm::vec3 position = registry.get<scene::transform>( e ).position;
                orca::agent& in = movers[ i ];
                in = { .position = xz( position ),
                       .velocity = xz( state.velocity ),
                       .preferred = glm::vec2( 0.0f ),
                       .radius = radius,
                       .max_speed = std::max( agent.speed, 0.0f ),
                       .priority = std::max( agent.priority, 1e-3f ) };
                mover_heights[ i ] = position.y;
                crowd_agent& internal = registry.get<crowd_agent>( e );
                if( state.status == agent_status::arrived && internal.waiting == 0 &&
                    glm::distance( in.position, xz( state.destination ) ) > agent.stopping_distance + radius )
                {
                    internal.waiting = next_order( registry );   // 押されて離れた(次の update で探し直して戻る)
                }
                if( internal.traversing || state.status != agent_status::moving || state.path.empty() )
                {
                    continue;
                }
                const float reach = std::max( 0.1f, agent.speed * delta_time );
                while( state.path.size() > 1 && !link_ahead( state ) && glm::distance( in.position, xz( state.path.front().position ) ) <= reach )
                {
                    state.path.erase( state.path.begin() );
                }
                if( link_ahead( state ) )   // link の始点に着いた: 渡り始める
                {
                    const path_corner end = state.path.front();
                    internal.traversing = start_link( position, end.position, *end.link, agent.speed );
                    state.path.erase( state.path.begin() );
                    state.status = agent_status::on_link;
                    state.link = end.link;
                    continue;
                }
                const float remaining = glm::distance( in.position, xz( state.path.front().position ) );
                if( state.path.size() == 1 && remaining <= std::max( agent.stopping_distance, 0.01f ) )
                {
                    state.status = internal.complete ? agent_status::arrived : agent_status::unreachable;
                    state.path.clear();
                    continue;
                }
                const glm::vec2 direction = ( xz( state.path.front().position ) - in.position ) / std::max( remaining, epsilon );
                float speed = in.max_speed;
                if( state.path.size() == 1 )   // 目的地の手前で止まれる速さに
                {
                    speed = std::min( speed, std::sqrt( 2.0f * std::max( agent.acceleration, 0.1f ) * ( remaining - agent.stopping_distance * 0.5f ) ) );
                    speed = std::min( speed, remaining / delta_time );
                }
                in.preferred = direction * std::max( speed, 0.0f );
            }
            return { movers, mover_heights };
        }

        // 4. 回避(ジョブで並列)。障害物はエージェントの後ろに並べる(避ける相手だけ)
        std::span<const glm::vec2> avoid_collisions( const preferred_motion& motion, std::span<const obstacle_disc> obstacles, float delta_time,
                                                     job::scheduler* jobs )
        {
            everyone.assign( motion.bodies.begin(), motion.bodies.end() );
            heights.assign( motion.heights.begin(), motion.heights.end() );
            max_radius = mesh->agent().radius;
            for( const obstacle_disc& o : obstacles )
            {
                everyone.push_back( { .position = xz( o.position ),
                                    .velocity = xz( o.velocity ),
                                    .preferred = xz( o.velocity ),
                                    .radius = o.radius,
                                    .max_speed = glm::length( xz( o.velocity ) ),
                                    .priority = obstacle_priority } );
                heights.push_back( o.position.y );
                max_radius = std::max( max_radius, o.radius );
            }
            cell_size = desc.neighbor_radius + max_radius;
            cells.clear();
            for( u32 i = 0; i < everyone.size(); ++i )
            {
                const glm::vec2 p = everyone[ i ].position / cell_size;
                cells.emplace_back( cell_key( static_cast<i32>( std::floor( p.x ) ), static_cast<i32>( std::floor( p.y ) ) ), i );
            }
            std::ranges::sort( cells );
            chosen.resize( motion.bodies.size() );
            const auto solve = [ & ]( job::range r, u32 ) {
                std::vector<u32> neighbors;
                orca::workspace work;
                for( u32 i = r.begin; i < r.end; ++i )
                {
                    chosen[ i ] = avoid( i, delta_time, neighbors, work );
                }
            };
            const u32 count = static_cast<u32>( chosen.size() );
            if( jobs != nullptr && count > 64 )
            {
                jobs->parallel_for( count, 32, solve );
            }
            else
            {
                solve( { 0, count }, 0 );
            }
            return chosen;
        }

        // 5. 動かす(NavMesh の上を滑らせる。物理のキャラクターは速度だけ渡す)
        void move_agents( entt::registry& registry, std::span<const entt::entity> agents, std::span<const orca::agent> bodies,
                          std::span<const glm::vec2> velocities, float delta_time )
        {
            for( std::size_t i = 0; i < agents.size(); ++i )
            {
                const entt::entity e = agents[ i ];
                const nav_agent& agent = registry.get<nav_agent>( e );
                nav_agent_state& state = registry.get<nav_agent_state>( e );
                crowd_agent& internal = registry.get<crowd_agent>( e );
                const orca::agent& in = bodies[ i ];
                if( internal.traversing )   // link を渡る(物理のキャラクターも位置を直接)
                {
                    bool finished = false;
                    const glm::vec3 p = advance_link( *internal.traversing, delta_time, finished );
                    state.velocity = ( internal.traversing->to - internal.traversing->from ) / internal.traversing->duration;
                    registry.patch<scene::transform>( e, [ & ]( scene::transform& tr ) { tr.position = p; } );
                    if( physics::character_input* input = registry.try_get<physics::character_input>( e ) )
                    {
                        input->move_velocity = glm::vec3( 0.0f );   // 物理は動かさない
                    }
                    if( finished )
                    {
                        internal.traversing.reset();
                        internal.polygon = 0;   // 着いた所で探し直す
                        state.link.reset();
                        if( state.status == agent_status::on_link )
                        {
                            state.status = !state.path.empty() ? agent_status::moving
                                           : internal.complete ? agent_status::arrived
                                                               : agent_status::unreachable;
                        }
                    }
                    continue;
                }
                glm::vec2 change = velocities[ i ] - in.velocity;
                const float max_change = std::max( agent.acceleration, 0.0f ) * delta_time;
                if( const float length = glm::length( change ); length > max_change )
                {
                    change *= max_change / length;
                }
                const glm::vec2 velocity = in.velocity + change;
                if( registry.all_of<physics::character_controller>( e ) )
                {
                    registry.get_or_emplace<physics::character_input>( e ).move_velocity = glm::vec3( velocity.x, 0.0f, velocity.y );
                    state.velocity = glm::vec3( velocity.x, 0.0f, velocity.y );
                    continue;
                }
                if( internal.polygon == 0 || glm::dot( velocity, velocity ) < 1e-8f )
                {
                    state.velocity = glm::vec3( 0.0f );
                    continue;
                }
                const glm::vec3 from = registry.get<scene::transform>( e ).position;
                const glm::vec3 wanted = from + glm::vec3( velocity.x, 0.0f, velocity.y ) * delta_time;
                glm::vec3 moved = from;
                int visited_count = 0;
                if( dtStatusFailed( detour->moveAlongSurface( internal.polygon, &from.x, &wanted.x, &filter, &moved.x, visited.data(), &visited_count,
                                                                  static_cast<int>( visited.size() ) ) ) ||
                    visited_count == 0 )
                {
                    internal.polygon = 0;   // NavMesh が替わったなど。次に探し直す
                    state.velocity = glm::vec3( 0.0f );
                    continue;
                }
                internal.polygon = visited[ static_cast<std::size_t>( visited_count - 1 ) ];
                float height = moved.y;
                if( dtStatusSucceed( detour->getPolyHeight( internal.polygon, &moved.x, &height ) ) )
                {
                    moved.y = height;
                }
                state.velocity = glm::vec3( moved.x - from.x, 0.0f, moved.z - from.z ) / delta_time;   // 壁で止まった分は速度にも
                registry.patch<scene::transform>( e, [ & ]( scene::transform& t ) {
                    t.position = moved;
                    if( agent.face_movement && glm::dot( velocity, velocity ) > 0.01f )
                    {
                        const glm::quat facing = glm::angleAxis( std::atan2( velocity.x, velocity.y ), glm::vec3( 0.0f, 1.0f, 0.0f ) );
                        t.rotation = glm::slerp( t.rotation, facing, std::min( 1.0f, delta_time * 10.0f ) );
                    }
                } );
            }
        }
    };

    crowd::crowd( const crowd_desc& desc ) : m_impl( std::make_unique<impl>( desc ) ) {}
    crowd::~crowd() = default;
    crowd::crowd( crowd&& ) noexcept = default;
    crowd& crowd::operator=( crowd&& ) noexcept = default;

    const crowd_statistics& crowd::statistics() const noexcept { return m_impl->stats; }

    void crowd::tiles_changed( entt::registry& registry, std::span<const tile_coord> tiles )
    {
        const nav_mesh* mesh = m_impl->mesh;
        if( mesh == nullptr || tiles.empty() )
        {
            return;
        }
        const auto changed = [ & ]( const glm::vec3& p ) { return std::ranges::find( tiles, mesh->tile_of( p ) ) != tiles.end(); };
        const float step = mesh->tile_width() * 0.5f;
        for( auto [ e, internal, state, t ] : registry.view<crowd_agent, nav_agent_state, const scene::transform>().each() )
        {
            if( changed( t.position ) )
            {
                internal.polygon = 0;   // 作り直したタイルの多角形は使えない
            }
            if( state.status != agent_status::moving || internal.waiting != 0 )
            {
                continue;
            }
            bool crosses = false;   // 残りの経路の線分を、タイルの幅の半分ずつ調べる
            glm::vec3 from = t.position;
            for( const path_corner& c : state.path )
            {
                const glm::vec3& corner = c.position;
                const float length = glm::distance( from, corner );
                const int samples = static_cast<int>( length / step ) + 1;
                for( int k = 0; k <= samples && !crosses; ++k )
                {
                    crosses = changed( glm::mix( from, corner, static_cast<float>( k ) / static_cast<float>( samples ) ) );
                }
                from = corner;
                if( crosses )
                {
                    break;
                }
            }
            if( crosses )
            {
                internal.waiting = next_order( registry );
            }
        }
    }

    void crowd::mesh_replaced() noexcept { m_impl->mesh = nullptr; }

    void crowd::update( entt::registry& registry, const nav_mesh* mesh, float delta_time, job::scheduler* jobs, std::span<const obstacle_disc> obstacles )
    {
        const auto started = std::chrono::steady_clock::now();
        impl& m = *m_impl;
        m.stats = {};
        if( mesh == nullptr )
        {
            return;
        }
        if( mesh != m.mesh )
        {
            m.use_mesh( registry, mesh );
        }
        const std::span<const entt::entity> agents = m.receive( registry, delta_time );
        m.plan( registry, agents );
        if( delta_time > 0.0f )   // 0 なら経路だけ
        {
            const preferred_motion motion = m.prefer( registry, agents, delta_time );
            const std::span<const glm::vec2> velocities = m.avoid_collisions( motion, obstacles, delta_time, jobs );
            m.move_agents( registry, agents, motion.bodies, velocities, delta_time );
        }
        m.stats.milliseconds = std::chrono::duration<float, std::milli>( std::chrono::steady_clock::now() - started ).count();
    }
}
