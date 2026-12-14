#include "ne/editor/selection_picker.h"

#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"
#include "ne/scene/prefab.h"

#include <algorithm>
#include <limits>

namespace ne::editor
{
    namespace
    {
        // メッシュの無い、場所だけのもの(画面の上のマークで選ぶ)
        bool has_icon( const entt::registry& registry, const scene::component_registry& components, entt::entity e )
        {
            if( registry.all_of<scene::mesh_renderer>( e ) )
            {
                return false;   // メッシュは GPU で当てる
            }
            return std::ranges::any_of( components.components(),
                                        [ & ]( const scene::component_info& c ) { return c.traits.marker && c.find( registry, e ) != nullptr; } );
        }
    }

    namespace
    {
        struct icon_hit
        {
            entt::entity entity = entt::null;
            float distance = 0.0f;   // カメラからの距離
        };

        // 画面の上で pixel から radius 以内の、一番近いマーク
        icon_hit find_icon( const entt::registry& registry, const scene::component_registry& components, const ui::world_camera& camera,
                            glm::vec2 pixel, float radius, entt::entity skip )
        {
            icon_hit found;
            float best = std::numeric_limits<float>::max();
            for( const entt::entity e : registry.view<scene::transform>() )
            {
                if( e == skip || !has_icon( registry, components, e ) )
                {
                    continue;
                }
                const glm::vec3 position = glm::vec3( scene::world_matrix( registry, e )[ 3 ] );
                const std::optional<glm::vec2> screen = camera.to_screen( position );
                const float distance = screen ? glm::distance( *screen, pixel ) : best;
                if( distance <= radius && distance < best )
                {
                    best = distance;
                    found = { .entity = e, .distance = glm::distance( position, camera.position ) };
                }
            }
            return found;
        }
    }

    entt::entity prefab_aware_selection( const entt::registry& registry, entt::entity hit, entt::entity current, bool exact )
    {
        if( hit == entt::null || exact )
        {
            return hit;
        }
        const std::optional<scene::prefab_location> location = scene::locate_prefab_part( registry, hit );
        if( !location )
        {
            return hit;
        }
        // 今の選びが同じインスタンスの中(ルートかパーツ)なら、クリックしたパーツへ進む
        const bool inside = current != entt::null && registry.valid( current ) &&
                            ( current == location->instance || [ & ] {
                                  const auto selected = scene::locate_prefab_part( registry, current );
                                  return selected && selected->instance == location->instance;
                              }() );
        return inside ? hit : location->instance;
    }

    void selection_picker::update( const entt::registry& registry, const scene::component_registry& components, const platform::input_state& input,
                                   const ui::world_camera& camera, render::view_parameters& parameters, entt::entity skip )
    {
        using platform::mouse_button;
        if( input.down( mouse_button::right ) )
        {
            m_press.reset();   // カメラを動かしている間は選ばない
            return;
        }
        // ボタンのイベントの順に見る(1 フレームの中で押して離しても拾う)。手前の UI が使ったイベントは input に無い
        for( const platform::pointer_event& event : input.pointer_events )
        {
            if( event.button != mouse_button::left )
            {
                continue;
            }
            if( event.down )
            {
                m_press = event.position;
            }
            else if( m_press )
            {
                const bool still = glm::distance( *m_press, event.position ) <= m_options.click_distance;
                m_press.reset();
                if( still )
                {
                    click( { registry, components, camera, skip }, event.position, input.down( platform::key::alt ), parameters );
                    m_pending->additive = input.down( platform::key::control );
                }
            }
        }
    }

    void selection_picker::click( const pick_scene& pickables, glm::vec2 pixel, bool exact, render::view_parameters& parameters )
    {
        const icon_hit icon =
            find_icon( pickables.registry, pickables.components, pickables.camera, pixel, m_options.icon_radius * pickables.camera.scale, pickables.skip );
        m_pending = pending_click{ .id = m_next_id++,
                                   .exact = exact,
                                   .icon = icon.entity,
                                   .icon_distance = icon.distance,
                                   .camera = pickables.camera.position };
        render::picking picking;
        if( const render::picking* existing = parameters.find<render::picking>() )
        {
            picking = *existing;   // 同じフレームのほかの要求を残す
        }
        picking.requests.push_back( { .id = m_pending->id, .pixel = pixel } );
        parameters.set( std::move( picking ) );
    }

    std::optional<entt::entity> selection_picker::receive( const entt::registry& registry, const render::view_outputs& outputs, entt::entity current )
    {
        const render::pick_hits* hits = outputs.find<render::pick_hits>();
        if( !m_pending || !hits )
        {
            return std::nullopt;
        }
        for( const render::pick_hit& hit : hits->hits )
        {
            if( hit.id != m_pending->id )
            {
                continue;   // 前のクリック(捨てた)
            }
            const pending_click pending = *m_pending;
            m_pending.reset();
            m_additive = pending.additive;
            entt::entity chosen = hit.entity != entt::null && registry.valid( hit.entity ) ? hit.entity : entt::null;
            const bool icon = pending.icon != entt::null && registry.valid( pending.icon );
            if( icon && ( chosen == entt::null || pending.icon_distance < glm::distance( hit.position, pending.camera ) ) )
            {
                chosen = pending.icon;   // マークの方が手前
            }
            return prefab_aware_selection( registry, chosen, current, pending.exact );
        }
        return std::nullopt;
    }
}
