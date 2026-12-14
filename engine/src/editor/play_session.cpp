#include "play_session.h"

#include "ne/core/log.h"
#include "ne/scene/scene_file.h"

#include <algorithm>
#include <vector>

namespace ne::editor
{
    play_session::play_session( entt::registry& registry, const scene::component_registry& components, start_function start,
                                std::function<void()> clear_scene )
        : m_registry( registry ),
          m_components( components ),
          m_start( std::move( start ) ),
          m_clear_scene( clear_scene ? std::move( clear_scene ) : std::function<void()>( [ &registry ] { registry.clear(); } ) )
    {
    }

    play_session::~play_session()
    {
        m_game.reset();   // シーンはそのまま(エディタを閉じる)
    }

    result<void> play_session::play( selection& selected )
    {
        if( playing() )
        {
            return {};
        }
        if( !m_start )
        {
            return make_error( "このゲームは再生できません(run_editor() に start を渡していない)" );
        }
        m_snapshot = scene::save_scene( m_registry, m_components, &m_saved );
        const auto chosen = std::ranges::find( m_saved, selected.entity() );
        m_selected = chosen != m_saved.end() ? std::optional<std::size_t>( static_cast<std::size_t>( chosen - m_saved.begin() ) ) : std::nullopt;

        auto game = m_start();
        if( !game )
        {
            m_snapshot.clear();
            m_saved.clear();
            return game.error();
        }
        m_game = std::move( game ).value();
        m_state = play_state::playing;
        m_time = 0.0f;
        m_stop_requested = false;
        return {};
    }

    void play_session::set_paused( bool paused ) noexcept
    {
        if( playing() )
        {
            m_state = paused ? play_state::paused : play_state::playing;
        }
    }

    std::vector<std::pair<entt::entity, entt::entity>> play_session::stop( selection& selected )
    {
        std::vector<std::pair<entt::entity, entt::entity>> moved;
        if( !playing() )
        {
            return moved;
        }
        m_clear_scene();   // 中身が持つもの(アセットの置き場など)を指すコンポーネントを先に消す
        m_game.reset();
        m_state = play_state::editing;
        m_stop_requested = false;
        selected.clear();
        auto loaded = scene::load_scene( m_snapshot, m_registry, m_components );
        m_snapshot.clear();
        if( !loaded )
        {
            log_error( "再生する前のシーンに戻せません: {}", loaded.error().message );
            m_saved.clear();
            return moved;
        }
        for( const std::string& warning : loaded->warnings )
        {
            log_warning( "再生する前のシーンに戻す: {}", warning );
        }
        if( m_selected && *m_selected < loaded->entities.size() )
        {
            selected.select( loaded->entities[ *m_selected ] );
        }
        for( std::size_t i = 0; i < m_saved.size() && i < loaded->entities.size(); ++i )
        {
            moved.emplace_back( m_saved[ i ], loaded->entities[ i ] );
        }
        m_saved.clear();
        return moved;
    }

    void play_session::update( app::frame_context& frame )
    {
        if( !running() || !m_game )
        {
            return;
        }
        m_time += frame.delta_time;
        frame.time = m_time;
        if( !m_game->update( frame ) )
        {
            m_stop_requested = true;
        }
    }

    void play_session::late_update( app::frame_context& frame )
    {
        if( running() && m_game && !m_stop_requested )
        {
            frame.time = m_time;
            m_game->late_update( frame );
        }
    }

    app::offscreen_view game_view( const app::frame_packet& packet, u32 pipeline, const render::render_target& target )
    {
        app::offscreen_view view{ .pipeline = pipeline,
                                  .target = target,
                                  .view = packet.view,
                                  .lens = packet.lens,
                                  .background = packet.background,
                                  .parameters = packet.parameters };
        render::lod_settings lod = view.parameters.get<render::lod_settings>();
        lod.keep_state = false;
        view.parameters.set( lod );
        return view;
    }
}
