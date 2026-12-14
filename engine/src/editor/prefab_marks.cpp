#include "ne/editor/prefab_marks.h"

#include <algorithm>

namespace ne::editor
{
    prefab_marks::prefab_marks() : m_baseline( std::make_unique<scene::prefab_baseline_cache>() ) {}

    prefab_marks::~prefab_marks() = default;

    void prefab_marks::clear() noexcept
    {
        m_location.reset();
        m_root = false;
        m_instance = entt::null;
        m_overrides.clear();
    }

    void prefab_marks::reset_baseline() { m_baseline = std::make_unique<scene::prefab_baseline_cache>(); }

    void prefab_marks::refresh( const entt::registry& registry, const scene::component_registry& components, entt::entity e )
    {
        clear();
        if( e == entt::null || !registry.valid( e ) )
        {
            return;
        }
        m_location = scene::locate_prefab_part( registry, e );
        m_root = !m_location && registry.all_of<scene::prefab_instance>( e );
        m_instance = m_location ? m_location->instance : m_root ? e : entt::null;
        if( m_instance != entt::null && registry.valid( m_instance ) && registry.all_of<scene::prefab_instance>( m_instance ) )
        {
            m_overrides = scene::prefab_overrides( registry, components, m_instance, m_baseline.get() );
        }
    }

    const scene::prefab_override* prefab_marks::find( std::string_view component, std::string_view field, scene::prefab_change change ) const
    {
        if( !m_location )
        {
            return nullptr;
        }
        const auto it = std::ranges::find_if( m_overrides, [ & ]( const scene::prefab_override& o ) {
            return o.change == change && o.part == m_location->part && o.component == component && ( field.empty() || o.field == field );
        } );
        return it != m_overrides.end() ? &*it : nullptr;
    }

    std::vector<std::string_view> prefab_marks::removed_components() const
    {
        std::vector<std::string_view> out;
        if( m_location )
        {
            for( const scene::prefab_override& o : m_overrides )
            {
                if( o.part == m_location->part && o.change == scene::prefab_change::remove_component )
                {
                    out.push_back( o.component );
                }
            }
        }
        return out;
    }
}
