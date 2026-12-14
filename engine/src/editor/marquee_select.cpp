#include "marquee_select.h"

#include "ne/editor/selection_picker.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"

#include "panel_helpers.h"
#include "view_focus.h"

#include <algorithm>
#include <limits>
#include <unordered_set>

namespace ne::editor
{
    namespace
    {
        bool is_marker( const entt::registry& registry, const scene::component_registry& components, entt::entity e )
        {
            return std::ranges::any_of( components.components(),
                                        [ & ]( const scene::component_info& c ) { return c.traits.marker && c.find( registry, e ) != nullptr; } );
        }

        // 境界の箱を画面に映した四角の中心(角がカメラの後ろなら、箱の中心を映した点)
        std::optional<glm::vec2> screen_center( const ui::world_camera& camera, const world_box& box )
        {
            glm::vec2 lo( std::numeric_limits<float>::max() );
            glm::vec2 hi( std::numeric_limits<float>::lowest() );
            for( int corner = 0; corner < 8; ++corner )
            {
                const glm::vec3 p( ( corner & 1 ) ? box.max.x : box.min.x, ( corner & 2 ) ? box.max.y : box.min.y, ( corner & 4 ) ? box.max.z : box.min.z );
                const std::optional<glm::vec2> s = camera.to_screen( p );
                if( !s )
                {
                    return camera.to_screen( box.center() );
                }
                lo = glm::min( lo, *s );
                hi = glm::max( hi, *s );
            }
            return ( lo + hi ) * 0.5f;
        }
    }

    std::vector<entt::entity> marquee_candidates( const entt::registry& registry, const scene::component_registry& components,
                                                  const ui::world_camera& camera, const ui::rect& area, entt::entity skip )
    {
        std::vector<entt::entity> out;
        std::unordered_set<entt::entity> seen;
        for( const entt::entity e : registry.view<scene::transform>() )
        {
            if( e == skip )
            {
                continue;
            }
            std::optional<glm::vec2> point;
            if( const std::optional<world_box> box = mesh_bounds( registry, e ) )
            {
                point = screen_center( camera, *box );
            }
            else if( !registry.all_of<scene::mesh_renderer>( e ) && is_marker( registry, components, e ) )
            {
                point = camera.to_screen( glm::vec3( scene::world_matrix( registry, e )[ 3 ] ) );
            }
            if( !point || !area.contains( *point ) )
            {
                continue;
            }
            const entt::entity chosen = prefab_aware_selection( registry, e, entt::null );   // パーツは一番外のルートに上げる
            if( seen.insert( chosen ).second )
            {
                out.push_back( chosen );
            }
        }
        return out;
    }

    std::optional<ui::rect> marquee_select::area() const noexcept
    {
        if( !m_active || !m_press )
        {
            return std::nullopt;
        }
        return ui::rect{ glm::min( *m_press, m_cursor ), glm::max( *m_press, m_cursor ) };
    }

    void marquee_select::cancel( selection& selected )
    {
        if( m_active )
        {
            selected.set( m_before, m_before_primary );
        }
        m_active = false;
        m_press.reset();
        m_hits.clear();
    }

    bool marquee_select::update( const platform::input_state& input, const entt::registry& registry, const scene::component_registry& components,
                                 const ui::world_camera& camera, selection& selected, entt::entity skip )
    {
        using platform::key;
        using platform::mouse_button;
        if( input.down( mouse_button::right ) || ( !m_active && input.down( key::alt ) ) )
        {
            m_press.reset();   // カメラを動かしている間は始めない
            return false;
        }
        if( m_active && input.pressed( key::escape ) )
        {
            cancel( selected );
            return true;
        }
        m_cursor = input.cursor;
        bool released = false;
        for( const platform::pointer_event& event : input.pointer_events )
        {
            if( event.button != mouse_button::left )
            {
                continue;
            }
            if( event.down )
            {
                m_press = event.position;
                m_mode = input.down( key::control ) ? marquee_mode::remove : input.down( key::shift ) ? marquee_mode::add : marquee_mode::replace;
            }
            else
            {
                m_cursor = event.position;
                released = true;
            }
        }
        if( !m_press )
        {
            return false;
        }
        if( !m_active && glm::distance( m_cursor, *m_press ) > m_start_distance && ( input.down( mouse_button::left ) || released ) )
        {
            m_active = true;
            m_before.assign( selected.entities().begin(), selected.entities().end() );
            m_before_primary = selected.entity();
            m_hits.clear();
        }
        bool changed = false;
        if( m_active )
        {
            std::vector<entt::entity> hits = marquee_candidates( registry, components, camera, *area(), skip );
            if( hits != m_hits || released )
            {
                std::vector<entt::entity> next;
                switch( m_mode )
                {
                case marquee_mode::replace: next = hits; break;
                case marquee_mode::add:
                    next = m_before;
                    for( const entt::entity e : hits )
                    {
                        if( std::ranges::find( next, e ) == next.end() )
                        {
                            next.push_back( e );
                        }
                    }
                    break;
                case marquee_mode::remove:
                    next = m_before;
                    std::erase_if( next, [ & ]( entt::entity e ) { return std::ranges::find( hits, e ) != hits.end(); } );
                    break;
                }
                const entt::entity primary = std::ranges::find( next, m_before_primary ) != next.end() ? m_before_primary : entt::null;
                if( !std::ranges::equal( next, selected.entities() ) )
                {
                    selected.set( next, primary );
                    changed = true;
                }
                m_hits = std::move( hits );
            }
        }
        if( released || !input.down( mouse_button::left ) )
        {
            m_active = false;   // 離した(ほかの UI に取られて離したイベントが来なくても)
            m_press.reset();
            m_hits.clear();
        }
        return changed;
    }
}
