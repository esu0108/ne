#include "ne/nav/nav_world.h"

#include "ne/core/log.h"
#include "ne/nav/components.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"

#include <entt/entity/registry.hpp>
#include <glm/gtc/constants.hpp>

#include <cmath>
#include <optional>
#include <unordered_map>
#include <vector>

namespace ne::nav
{
    namespace
    {
        // 障害物ごとに覚えること
        struct obstacle_track
        {
            glm::vec3 anchor = glm::vec3( 0.0f );     // 止まり始めた所
            float anchor_yaw = 0.0f;
            glm::vec3 previous = glm::vec3( 0.0f );   // 前のフレームの位置(速度)
            glm::vec3 velocity = glm::vec3( 0.0f );
            float still = 0.0f;                       // 止まっている秒
            obstacle_id carved = 0;
            bool seen = false;
        };

        float yaw_difference( float a, float b ) noexcept
        {
            const float d = std::remainder( a - b, glm::two_pi<float>() );
            return std::abs( d );
        }

        float yaw_of( const obstacle_shape& s ) noexcept
        {
            const auto* box = std::get_if<box_obstacle>( &s );
            return box != nullptr ? box->yaw : 0.0f;
        }

        // 動いている障害物を避ける円の半径
        float disc_radius( const obstacle_shape& s ) noexcept
        {
            if( const auto* box = std::get_if<box_obstacle>( &s ) )
            {
                return glm::length( glm::vec2( box->half_extents.x, box->half_extents.z ) );
            }
            return std::get<cylinder_obstacle>( s ).radius;
        }
    }

    struct nav_world::impl
    {
        explicit impl( const nav_world_desc& d ) : desc( d ), agents( d.crowd ) {}

        nav_world_desc desc;
        nav::crowd agents;
        const nav_mesh* source = nullptr;   // 焼いたもの
        std::optional<nav_mesh> copy;       // 動く障害物を使うならコピー(穴を開ける)
        std::unordered_map<entt::entity, obstacle_track> tracks;
        std::vector<obstacle_disc> discs;
        std::vector<tile_coord> changed;
        bool up_to_date = true;

        obstacle_tiles* editable() noexcept { return copy ? copy->obstacles() : nullptr; }
        const nav_mesh* current() const noexcept { return copy ? &*copy : source; }

        void use( const nav_mesh* baked )
        {
            source = baked;
            copy.reset();
            tracks.clear();   // 穴は前のコピーのもの
            agents.mesh_replaced();   // コピーは同じ場所に作り直すので、アドレスでは変わったと分からない
            if( baked != nullptr && baked->obstacles() != nullptr )
            {
                auto made = baked->clone();
                if( made )
                {
                    copy.emplace( std::move( made ).value() );
                }
                else
                {
                    log_error( "NavMesh のコピーを作れません(障害物の穴を開けません): {}", made.error().message );
                }
            }
        }

        void update_obstacles( entt::registry& registry, float delta_time )
        {
            discs.clear();
            for( auto& [ e, track ] : tracks )
            {
                track.seen = false;
            }
            obstacle_tiles* holes = editable();   // 穴を開けるコピー(動く障害物を使わなければ無し)
            for( const auto [ e, obstacle, local ] : registry.view<const nav_obstacle, const scene::transform>().each() )
            {
                const scene::transform pose = scene::world_pose( registry, e );
                const obstacle_shape shape = world_obstacle_shape( obstacle, pose );
                auto [ it, created ] = tracks.try_emplace( e );
                obstacle_track& track = it->second;
                track.seen = true;
                if( created )
                {
                    track.anchor = track.previous = pose.position;
                    track.anchor_yaw = yaw_of( shape );
                }
                track.velocity = delta_time > 0.0f ? ( pose.position - track.previous ) / delta_time : glm::vec3( 0.0f );
                track.previous = pose.position;
                const bool moved = glm::distance( pose.position, track.anchor ) > desc.obstacle_move_tolerance ||
                                   yaw_difference( yaw_of( shape ), track.anchor_yaw ) > glm::radians( 3.0f );
                if( moved )
                {
                    track.anchor = pose.position;
                    track.anchor_yaw = yaw_of( shape );
                    track.still = 0.0f;
                    if( track.carved != 0 && holes != nullptr )
                    {
                        holes->remove( track.carved );
                        track.carved = 0;
                    }
                }
                else
                {
                    track.still += delta_time;
                }
                const bool carve = obstacle.carve && holes != nullptr;
                if( carve && track.carved == 0 && track.still >= obstacle.carve_delay )
                {
                    if( auto added = holes->add( shape ); added )
                    {
                        track.carved = *added;
                    }
                }
                else if( !carve && track.carved != 0 )   // carve を外した
                {
                    holes->remove( track.carved );
                    track.carved = 0;
                }
                if( track.carved == 0 )
                {
                    discs.push_back( { .position = pose.position, .velocity = track.velocity, .radius = disc_radius( shape ) } );
                }
            }
            for( auto it = tracks.begin(); it != tracks.end(); )   // 外した・消したもの
            {
                if( !it->second.seen )
                {
                    if( it->second.carved != 0 && holes != nullptr )
                    {
                        holes->remove( it->second.carved );
                    }
                    it = tracks.erase( it );
                }
                else
                {
                    ++it;
                }
            }
            changed.clear();
            up_to_date = holes == nullptr || holes->update( desc.obstacle_tiles_per_update, &changed );
        }
    };

    nav_world::nav_world( const nav_world_desc& desc ) : m_impl( std::make_unique<impl>( desc ) ) {}
    nav_world::~nav_world() = default;
    nav_world::nav_world( nav_world&& ) noexcept = default;
    nav_world& nav_world::operator=( nav_world&& ) noexcept = default;

    void nav_world::update( entt::registry& registry, float delta_time, job::scheduler* jobs )
    {
        update( registry, baked_nav_mesh( registry ), delta_time, jobs );
    }

    void nav_world::update( entt::registry& registry, const nav_mesh* baked, float delta_time, job::scheduler* jobs )
    {
        impl& m = *m_impl;
        if( baked != m.source )
        {
            m.use( baked );
        }
        m.update_obstacles( registry, delta_time );
        if( !m.changed.empty() )
        {
            m.agents.tiles_changed( registry, m.changed );
        }
        m.agents.update( registry, m.current(), delta_time, jobs, m.discs );
    }

    void nav_world::clear()
    {
        impl& m = *m_impl;
        m.agents = nav::crowd( m.desc.crowd );   // 経路・探索・数えたもの
        m.source = nullptr;
        m.copy.reset();
        m.tracks.clear();
        m.discs.clear();
        m.changed.clear();
        m.up_to_date = true;
    }

    const nav_mesh* nav_world::mesh() const noexcept { return m_impl->current(); }
    nav::crowd& nav_world::crowd() noexcept { return m_impl->agents; }
    bool nav_world::obstacles_up_to_date() const noexcept { return m_impl->up_to_date; }

    u32 nav_world::carved_obstacles() const noexcept
    {
        u32 count = 0;
        for( const auto& [ e, track ] : m_impl->tracks )
        {
            count += track.carved != 0 ? 1 : 0;
        }
        return count;
    }
}
