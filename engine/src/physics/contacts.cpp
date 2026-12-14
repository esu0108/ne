#include "contacts.h"

#include "layers.h"

#include <algorithm>
#include <tuple>

namespace ne::physics::detail
{
    void contact_collector::OnContactAdded( const JPH::Body& body1, const JPH::Body& body2, const JPH::ContactManifold& manifold,
                                            JPH::ContactSettings& )
    {
        if( ( ( body1.GetUserData() | body2.GetUserData() ) & report_contacts_bit ) == 0 )
        {
            return;
        }
        const JPH::SubShapeIDPair key( body1.GetID(), manifold.mSubShapeID1, body2.GetID(), manifold.mSubShapeID2 );
        const JPH::uint64 pair = body_pair( body1.GetID(), body2.GetID() );

        // ここでの速度は、接触を解く前の値(Jolt の説明のとおり。衝突の強さの見積もりに使える)
        const JPH::RVec3 point = manifold.GetWorldSpaceContactPointOn1( 0 );
        const JPH::Vec3 normal = manifold.mWorldSpaceNormal;
        const JPH::Vec3 relative = body1.GetLinearVelocity() - body2.GetLinearVelocity();

        std::lock_guard lock( m_mutex );
        const auto [ sub, inserted ] = m_sub_pairs.try_emplace( key, sub_contact{ pair } );
        if( !inserted )
        {
            sub->second.suspended = false;   // 眠っていた物体が起きて、また触れた(数え直さない)
            return;
        }
        touching& t = m_pairs[ pair ];
        if( t.count++ == 0 )
        {
            t.a = entity_of( body1.GetUserData() );
            t.b = entity_of( body2.GetUserData() );
            m_events.push_back( { .type = contact_event_type::begin, .a = t.a, .b = t.b, .position = to_glm( JPH::Vec3( point ) ),
                                  .normal = to_glm( normal ), .approach_speed = std::max( relative.Dot( normal ), 0.0f ) } );
        }
    }

    void contact_collector::OnContactRemoved( const JPH::SubShapeIDPair& key )
    {
        // ここでは物体の状態(眠ったかどうか)を確認できないので、ステップの後に flush() で処理する
        std::lock_guard lock( m_mutex );
        if( m_sub_pairs.contains( key ) )
        {
            m_removed.push_back( key );
        }
    }

    void contact_collector::flush( const JPH::BodyInterface& bodies, std::vector<contact_event>& out )
    {
        const auto asleep = [ & ]( const JPH::SubShapeIDPair& key ) {
            const JPH::BodyID a = key.GetBody1ID();
            const JPH::BodyID b = key.GetBody2ID();
            return bodies.IsAdded( a ) && bodies.IsAdded( b ) && !bodies.IsActive( a ) && !bodies.IsActive( b );
        };

        for( const JPH::SubShapeIDPair& key : m_removed )
        {
            const auto sub = m_sub_pairs.find( key );
            if( sub == m_sub_pairs.end() )
            {
                continue;
            }
            if( asleep( key ) )
            {
                if( !sub->second.suspended )
                {
                    sub->second.suspended = true;
                    m_suspended.push_back( key );
                }
                continue;
            }
            remove( sub );
        }
        m_removed.clear();

        // 保留: また触れた(保留が解けた)ものと、まだ眠っているものは残し、起きたのに触れなかったものは離れたとする
        std::size_t kept = 0;
        for( const JPH::SubShapeIDPair& key : m_suspended )
        {
            const auto sub = m_sub_pairs.find( key );
            if( sub == m_sub_pairs.end() || !sub->second.suspended )
            {
                continue;
            }
            if( asleep( key ) )
            {
                m_suspended[ kept++ ] = key;
                continue;
            }
            remove( sub );
        }
        m_suspended.resize( kept );

        std::sort( m_events.begin(), m_events.end(), []( const contact_event& x, const contact_event& y ) {
            const auto order = []( const contact_event& e ) {
                return std::tuple( entt::to_integral( e.a ), entt::to_integral( e.b ), static_cast<u8>( e.type ) );
            };
            return order( x ) < order( y );
        } );
        out.insert( out.end(), m_events.begin(), m_events.end() );
        m_events.clear();
    }

    void contact_collector::remove( sub_map::iterator sub )
    {
        const auto pair = m_pairs.find( sub->second.pair );
        m_sub_pairs.erase( sub );
        if( pair != m_pairs.end() && --pair->second.count == 0 )
        {
            m_events.push_back( { .type = contact_event_type::end, .a = pair->second.a, .b = pair->second.b } );
            m_pairs.erase( pair );
        }
    }
}
