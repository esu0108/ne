#include "sensors.h"

#include "ne/core/log.h"
#include "ne/physics/components.h"
#include "ne/scene/hierarchy.h"

#include "body_store.h"
#include "layers.h"

#include <algorithm>
#include <variant>

namespace ne::physics::detail
{
    namespace
    {
        bool by_number( entt::entity a, entt::entity b ) { return entt::to_integral( a ) < entt::to_integral( b ); }
    }

    void sensors::track( entt::entity e )
    {
        const collider& c = m_registry.get<collider>( e );
        if( std::holds_alternative<mesh_shape>( c.shape ) )
        {
            log_warning( "物理: センサーの形にメッシュは使えません(箱・球・カプセルにする。エンティティ {})", entt::to_integral( e ) );
            forget( e );
            return;
        }
        if( m_registry.all_of<rigid_body>( e ) )
        {
            log_warning( "物理: センサーの rigid_body は使いません(動かすには transform を書く。エンティティ {})", entt::to_integral( e ) );
        }
        if( !m_registry.all_of<sensor_state>( e ) )
        {
            m_registry.emplace<sensor_state>( e );
        }
    }

    void sensors::forget( entt::entity e )
    {
        if( sensor_state* state = m_registry.try_get<sensor_state>( e ) )
        {
            compare( e, state->inside, {} );
            m_registry.remove<sensor_state>( e );
        }
    }

    void sensors::release( entt::entity e )
    {
        for( auto [ sensor, state ] : m_registry.view<sensor_state>().each() )
        {
            const auto at = std::lower_bound( state.inside.begin(), state.inside.end(), e, by_number );
            if( at != state.inside.end() && *at == e )
            {
                state.inside.erase( at );
                m_pending.push_back( { .type = sensor_event_type::exit, .sensor = sensor, .other = e } );
            }
        }
    }

    void sensors::begin_update()
    {
        m_events.swap( m_pending );
        m_pending.clear();
    }

    void sensors::step()
    {
        for( auto [ e, state ] : m_registry.view<sensor_state>().each() )
        {
            collect( e, m_found );
            compare( e, state.inside, m_found );
            state.inside.assign( m_found.begin(), m_found.end() );
        }
    }

    std::span<const entt::entity> sensors::inside( entt::entity e ) const
    {
        const sensor_state* state = m_registry.valid( e ) ? m_registry.try_get<sensor_state>( e ) : nullptr;
        return state != nullptr ? std::span<const entt::entity>( state->inside ) : std::span<const entt::entity>();
    }

    void sensors::collect( entt::entity sensor, std::vector<entt::entity>& found )
    {
        found.clear();
        const collider* c = m_registry.try_get<collider>( sensor );
        if( c == nullptr || !m_registry.all_of<scene::transform>( sensor ) )
        {
            return;
        }
        const scene::transform pose = scene::world_pose( m_registry, sensor );
        const JPH::RefConst<JPH::Shape> s = make_shape( c->shape, pose.scale );   // メッシュは track() が断っている
        if( s == nullptr )
        {
            return;
        }
        // 動く物のレイヤーだけを調べる(地形や壁などの static は初めから候補に入らない)
        m_jolt.overlapping( *s, pose, overlap_targets::moving, m_jolt.pair_filter().table().mask( c->layer ), JPH::BodyID(), m_ids );
        const JPH::BodyInterface& bodies = m_jolt.bodies();
        for( const JPH::BodyID id : m_ids )
        {
            found.push_back( entity_of( bodies.GetUserData( id ) ) );   // キャラクターは内側の物体(kinematic)で当たる
        }
        std::sort( found.begin(), found.end(), by_number );
        found.erase( std::unique( found.begin(), found.end() ), found.end() );
    }

    void sensors::compare( entt::entity sensor, std::span<const entt::entity> before, std::span<const entt::entity> after )
    {
        // どちらもエンティティの番号の順なので、並べて比べる
        std::size_t i = 0;
        std::size_t j = 0;
        while( i < before.size() || j < after.size() )
        {
            if( j == after.size() || ( i < before.size() && by_number( before[ i ], after[ j ] ) ) )
            {
                m_events.push_back( { .type = sensor_event_type::exit, .sensor = sensor, .other = before[ i++ ] } );
            }
            else if( i == before.size() || by_number( after[ j ], before[ i ] ) )
            {
                m_events.push_back( { .type = sensor_event_type::enter, .sensor = sensor, .other = after[ j++ ] } );
            }
            else
            {
                ++i;
                ++j;
            }
        }
    }
}
