#include "game_viewport.h"

#include "ne/core/log.h"
#include "ne/scene/camera.h"
#include "ne/scene/components.h"

#include "editor_pipeline.h"
#include "scene_viewport.h"

#include <algorithm>

namespace ne::editor
{
    game_viewport::game_viewport( rhi::device& device, entt::registry& registry, play_session& play )
        : m_registry( registry ), m_play( play ), m_target( device, "editor_game" )
    {
    }

    void game_viewport::prepare( const app::frame_context& frame, const std::optional<ui::rect>& area )
    {
        m_area = area;
        m_size = area ? glm::max( glm::round( area->size() ), glm::vec2( 1.0f ) ) : glm::vec2( 1.0f );
        m_target.resize( area ? glm::uvec2( m_size ) : m_target.size(), frame );
    }

    void game_viewport::update_input( const platform::input_state& raw, bool pointer_free )
    {
        if( !m_play.playing() )
        {
            m_input_active = false;
            return;
        }
        const auto press = std::ranges::find_if( raw.pointer_events, []( const platform::pointer_event& p ) { return p.down; } );
        if( press != raw.pointer_events.end() )
        {
            const glm::vec2 p = press->position;
            m_input_active = m_area && pointer_free && m_area->contains( p );
        }
        if( raw.pressed( platform::key::f1 ) && raw.down( platform::key::shift ) )
        {
            m_input_active = false;
        }
    }

    void game_viewport::run( app::frame_context& frame, bool scene_changed )
    {
        bool has_view = m_play.playing();
        if( m_play.running() )
        {
            m_packet = {};
            m_input = offset_input( frame.input, m_area ? m_area->min : glm::vec2( 0.0f ) );   // パネルの中の位置
            m_gamepads = {};
            if( m_input_active )
            {
                std::copy_n( frame.gamepads.begin(), std::min<std::size_t>( frame.gamepads.size(), m_gamepads.size() ), m_gamepads.begin() );
            }
            else
            {
                strip_pointer( m_input );
                strip_keys( m_input );
            }
            m_focus.begin_frame( m_input, m_gamepads );
            app::frame_context game = context( frame );
            m_play.update( game );
            if( !m_packet.pipeline_parameters.empty() && !m_warned_parameters )
            {
                log_warning( "エディタでプレイしている間は、frame_packet::pipeline_parameters を使いません" );
                m_warned_parameters = true;
            }
        }
        else if( !m_play.playing() )
        {
            // 編集中: シーンの最初のカメラから見る(ゲームがコピーするもの)
            m_packet = {};
            const auto cameras = m_registry.view<scene::camera, scene::transform>();
            if( cameras.begin() != cameras.end() )
            {
                m_packet.look_through( m_registry, *std::ranges::min_element( cameras, {}, []( entt::entity e ) { return entt::to_entity( e ); } ) );
                has_view = true;
            }
        }
        m_drawn = m_area && has_view && m_target.valid();
        if( m_drawn )
        {
            app::offscreen_view view = game_view( m_packet, view_pipelines::game, m_target.target() );
            view.view_key = m_target.id();
            view.changed = m_play.running() || scene_changed || m_size != m_drawn_size;
            m_drawn_size = m_size;
            frame.packet.offscreen_views.push_back( std::move( view ) );
        }
    }

    void game_viewport::late_update( app::frame_context& frame )
    {
        if( m_play.running() )
        {
            app::frame_context game = context( frame );
            m_play.late_update( game );
        }
    }

    app::frame_context game_viewport::context( const app::frame_context& frame )
    {
        return app::frame_context{ .number = frame.number,
                                   .packet_index = frame.packet_index,
                                   .time = m_play.time(),
                                   .delta_time = frame.delta_time,
                                   .simulation = frame.simulation,
                                   .input = m_input,
                                   .gamepads = m_gamepads,
                                   .focus = m_focus,
                                   .packet = m_packet,
                                   .rendered = frame.rendered,
                                   .viewport = m_size };
    }
}
