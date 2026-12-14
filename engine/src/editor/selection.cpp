#include "ne/editor/selection.h"

#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"

#include <algorithm>

namespace ne::editor
{
    void selection::select( entt::entity e )
    {
        if( e == entt::null ? m_entities.empty() : ( m_entities.size() == 1 && m_entities[ 0 ] == e ) )
        {
            return;
        }
        m_entities.clear();
        m_lookup.clear();
        m_primary = e;
        if( e != entt::null )
        {
            m_entities.push_back( e );
            m_lookup.insert( e );
        }
        changed();
    }

    void selection::toggle( entt::entity e )
    {
        if( e == entt::null )
        {
            return;
        }
        if( m_lookup.erase( e ) > 0 )
        {
            std::erase( m_entities, e );
            if( m_primary == e )
            {
                m_primary = m_entities.empty() ? entt::entity( entt::null ) : m_entities.back();
            }
        }
        else
        {
            m_entities.push_back( e );
            m_lookup.insert( e );
            m_primary = e;
        }
        changed();
    }

    void selection::add( entt::entity e )
    {
        if( e == entt::null || ( m_primary == e && contains( e ) ) )
        {
            return;
        }
        if( m_lookup.insert( e ).second )
        {
            m_entities.push_back( e );
        }
        m_primary = e;
        changed();
    }

    void selection::set( std::span<const entt::entity> chosen_entities, entt::entity chosen_primary )
    {
        std::vector<entt::entity> list;
        std::unordered_set<entt::entity> lookup;
        for( const entt::entity e : chosen_entities )
        {
            if( e != entt::null && lookup.insert( e ).second )
            {
                list.push_back( e );
            }
        }
        const entt::entity chosen = lookup.contains( chosen_primary ) ? chosen_primary : list.empty() ? entt::entity( entt::null ) : list.back();
        if( list == m_entities && chosen == m_primary )
        {
            return;
        }
        m_entities = std::move( list );
        m_lookup = std::move( lookup );
        m_primary = chosen;
        changed();
    }

    void selection::validate( const entt::registry& registry )
    {
        if( std::ranges::all_of( m_entities, [ & ]( entt::entity e ) { return registry.valid( e ); } ) )
        {
            return;
        }
        std::erase_if( m_entities, [ & ]( entt::entity e ) { return !registry.valid( e ); } );
        std::erase_if( m_lookup, [ & ]( entt::entity e ) { return !registry.valid( e ); } );
        if( !registry.valid( m_primary ) )
        {
            m_primary = m_entities.empty() ? entt::entity( entt::null ) : m_entities.back();
        }
        changed();
    }

    std::vector<entt::entity> selection::roots( const entt::registry& registry ) const
    {
        std::vector<entt::entity> out;
        for( const entt::entity e : m_entities )
        {
            bool covered = false;
            for( entt::entity p = scene::parent_of( registry, e ); p != entt::null && !covered; p = scene::parent_of( registry, p ) )
            {
                covered = contains( p );
            }
            if( !covered )
            {
                out.push_back( e );
            }
        }
        return out;
    }

    std::vector<entt::entity> outline_targets_of( const entt::registry& registry, const selection& selected )
    {
        std::vector<entt::entity> targets;
        std::unordered_set<entt::entity> seen;
        for( const entt::entity e : selected.entities() )
        {
            for( const entt::entity t : outline_targets( registry, e ) )
            {
                if( seen.insert( t ).second )
                {
                    targets.push_back( t );
                }
            }
        }
        return targets;
    }

    std::vector<entt::entity> outline_targets( const entt::registry& registry, entt::entity selected )
    {
        std::vector<entt::entity> targets;
        if( selected == entt::null || !registry.valid( selected ) )
        {
            return targets;
        }
        std::vector<entt::entity> pending{ selected };
        while( !pending.empty() )
        {
            const entt::entity e = pending.back();
            pending.pop_back();
            if( registry.all_of<scene::mesh_renderer>( e ) )
            {
                targets.push_back( e );
            }
            scene::for_each_child( registry, e, [ & ]( entt::entity child ) { pending.push_back( child ); } );
        }
        return targets;
    }
}
