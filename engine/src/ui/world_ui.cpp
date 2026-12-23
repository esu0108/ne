#include "ne/ui/world_ui.h"

#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"
#include "ne/ui/document.h"
#include "ne/ui/interaction.h"
#include "ne/ui/text_field.h"

#include <entt/entity/registry.hpp>

#include <algorithm>

namespace ne::ui
{
    void world_ui_frame::clear()
    {
        m_panels.clear();
        for( const auto& list : m_lists )
        {
            list->clear();
        }
    }

    draw_list& world_ui_frame::add( const world_ui_panel& panel )
    {
        const std::size_t index = m_panels.size();
        if( index == m_lists.size() )
        {
            m_lists.push_back( std::make_unique<draw_list>() );
        }
        draw_list& list = *m_lists[ index ];
        list.clear();
        world_ui_panel& added = m_panels.emplace_back( panel );
        added.list = &list;
        return list;
    }

    namespace
    {
        bool within_distance( const world_panel& panel, const panel_placement& placement ) noexcept
        {
            return panel.max_distance <= 0.0f || placement.distance <= panel.max_distance;
        }

        // 板に渡すポインタの入力(point は板の座標)。pointer が false ならポインタは外にいる
        void set_pointer( platform::input_state& in, bool pointer, glm::vec2 point )
        {
            if( pointer )
            {
                in.cursor = point;
                in.cursor_inside = true;
                for( platform::pointer_event& e : in.pointer_events )
                {
                    e.position = point;   // 光線は1フレームに1本なので、イベントはすべて今の位置
                }
                return;
            }
            in.cursor = glm::vec2( -1.0f );
            in.cursor_inside = false;
            in.pointer_events.clear();
            in.buttons_down.reset();
            in.buttons_pressed.reset();
            in.wheel = 0.0f;
            in.wheel_horizontal = 0.0f;
        }

        // 板の四角(板の座標)を画面に投影して囲む。カメラの後ろの角があれば、投影できた角だけで囲む(全部後ろなら画面の外)
        rect screen_area( const panel_placement& placement, const rect& r, const world_camera& camera )
        {
            const glm::vec2 corners[] = { r.min, { r.max.x, r.min.y }, r.max, { r.min.x, r.max.y } };
            rect area{ glm::vec2( std::numeric_limits<float>::max() ), glm::vec2( std::numeric_limits<float>::lowest() ) };
            bool any = false;
            for( const glm::vec2 c : corners )
            {
                if( const std::optional<glm::vec2> s = camera.to_screen( glm::vec3( placement.world * glm::vec4( c, 0.0f, 1.0f ) ) ) )
                {
                    area.min = glm::min( area.min, *s );
                    area.max = glm::max( area.max, *s );
                    any = true;
                }
            }
            return any ? area : rect{ glm::vec2( -1.0f ), glm::vec2( -1.0f ) };
        }

        // 入力を渡せる板(見えていて、document と interaction がある)
        world_panel* usable_panel( entt::registry& registry, entt::entity e )
        {
            if( e == entt::null || !registry.valid( e ) || !registry.all_of<scene::transform>( e ) )
            {
                return nullptr;
            }
            world_panel* p = registry.try_get<world_panel>( e );
            return p && p->visible && p->doc && p->input ? p : nullptr;
        }

        bool capturing( entt::registry& registry, entt::entity e )
        {
            const world_panel* p = usable_panel( registry, e );
            return p && p->input->capturing();
        }

        void clear_keyboard( platform::input_state& in )
        {
            in.keys_down.reset();
            in.keys_pressed.reset();
            in.text_events.clear();
            in.composition = {};
        }
    }

    void world_ui::process( entt::registry& registry, const world_camera& camera, const world_ui_input& in )
    {
        if( !capturing( registry, m_capture ) )
        {
            m_capture = entt::null;
        }
        if( !usable_panel( registry, m_focused ) )
        {
            m_focused = entt::null;
        }
        const pointer_target target = find_target( registry, camera, in );
        focus_pressed( registry, in, target.panel );
        dispatch( registry, in, target );
        if( !capturing( registry, m_capture ) )
        {
            m_capture = entt::null;
        }
        m_hovered = target.panel;
    }

    world_ui::pointer_target world_ui::find_target( entt::registry& registry, const world_camera& camera, const world_ui_input& in ) const
    {
        pointer_target target;
        const bool cursor_ok = in.pointer_available && in.input.cursor_inside;
        const ray r = camera.ray_at( in.input.cursor );
        if( m_capture != entt::null )
        {
            // 押したまま: 外へ出ても平面との交わりを渡す。カーソルが外・平面の裏なら、最後の位置のまま離すのを待つ
            target = { m_capture, glm::vec2( -1.0f ) };
            const panel_placement placement = place_panel( registry.get<world_panel>( m_capture ), scene::world_pose( registry, m_capture ), camera );
            if( const std::optional<panel_hit> hit = cursor_ok ? intersect_panel( placement, r ) : std::nullopt )
            {
                target.point = hit->point;
            }
            return target;
        }
        if( !cursor_ok )
        {
            return target;
        }
        float nearest = in.blocking_distance;
        for( const entt::entity e : registry.view<world_panel, scene::transform>() )
        {
            const world_panel* p = usable_panel( registry, e );
            if( !p )
            {
                continue;
            }
            const panel_placement placement = place_panel( *p, scene::world_pose( registry, e ), camera );
            if( !within_distance( *p, placement ) )
            {
                continue;
            }
            const std::optional<panel_hit> hit = intersect_panel( placement, r );
            if( hit && hit->inside && hit->distance < nearest )
            {
                nearest = hit->distance;
                target = { e, hit->point };
            }
        }
        return target;
    }

    // 押した板にキーボードを渡す。何も無い所を押したら、どの板にも渡さない
    void world_ui::focus_pressed( entt::registry& registry, const world_ui_input& in, entt::entity target )
    {
        const bool pressed = std::ranges::any_of( in.input.pointer_events, []( const platform::pointer_event& e ) { return e.down; } );
        if( !pressed || !in.pointer_available || m_capture != entt::null )
        {
            return;
        }
        if( target != m_focused )
        {
            clear_focus( registry );
        }
        m_focused = target;
    }

    // 板ごとに入力を渡す(ポインタは target の板だけ、キーボードとゲームパッドは focused の板だけ)
    void world_ui::dispatch( entt::registry& registry, const world_ui_input& in, const pointer_target& target )
    {
        m_cursor = platform::cursor_shape::arrow;
        m_focused_text_input = false;
        m_committed_composition = false;
        for( const entt::entity e : registry.view<world_panel, scene::transform>() )
        {
            world_panel* p = usable_panel( registry, e );
            if( !p )
            {
                continue;
            }
            platform::input_state panel_input = in.input;
            set_pointer( panel_input, e == target.panel, target.point );
            const bool keyboard = e == m_focused;
            if( !keyboard )
            {
                clear_keyboard( panel_input );
            }
            p->input->process( panel_input, keyboard ? in.gamepads : std::span<const platform::gamepad_state>(), in.delta_time );
            for( text_field* field : p->text_fields )
            {
                field->process();   // 板の interaction の入力で。フォーカスを失ったフィールドは変換中の文字列を確定する
                m_committed_composition = m_committed_composition || field->committed_composition();
            }
            if( e == target.panel )
            {
                m_cursor = p->input->cursor();
                if( p->input->capturing() )
                {
                    m_capture = e;
                }
            }
            if( keyboard && p->input->focus().valid() )
            {
                m_focused_text_input = p->doc->visual( p->input->focus() ).text_input;
            }
        }
    }

    void world_ui::update( entt::registry& registry, const world_camera& camera, float delta_time, world_ui_frame& frame )
    {
        frame.clear();
        m_text_area.reset();
        auto panel_view = registry.view<world_panel, scene::transform>();
        for( const entt::entity e : panel_view )
        {
            const world_panel& p = panel_view.get<world_panel>( e );
            if( !p.visible || !p.doc || p.size.x <= 0.0f || p.size.y <= 0.0f )
            {
                continue;
            }
            const panel_placement placement = place_panel( p, scene::world_pose( registry, e ), camera );
            if( !within_distance( p, placement ) || !panel_in_view( placement, camera ) )
            {
                continue;   // 見えない板は並べない(アニメーションも止まる)
            }
            p.doc->update( placement.size, placement.scale, delta_time );
            for( const text_field* field : p.text_fields )   // キャレットの位置は document::update() の中で求めた
            {
                if( e == m_focused && field->focused() )
                {
                    m_text_area = screen_area( placement, field->caret_rect(), camera );
                }
            }
            draw_list& list = frame.add( { .world = placement.world, .size = placement.size, .depth = p.depth, .occluded_opacity = p.occluded_opacity } );
            p.doc->paint( list );   // 入力フィールドのキャレット・選択も重ねる(document_component)
        }
    }

    void world_ui::clear_focus( entt::registry& registry )
    {
        if( m_focused != entt::null && registry.valid( m_focused ) )
        {
            if( world_panel* p = registry.try_get<world_panel>( m_focused ); p && p->input )
            {
                p->input->set_focus( {} );
            }
        }
        m_focused = entt::null;
        m_focused_text_input = false;
    }
}
