#include "play_controller.h"

#include "ne/core/log.h"
#include "ne/scene/scene.h"

#include "editor_workspaces.h"

namespace ne::editor
{
    play_controller::play_controller( play_controller_desc desc )
        : m_log( desc.log ),
          m_console( desc.console ),
          m_scene( desc.scene ),
          m_shell( desc.shell ),
          m_selected( desc.selected ),
          m_play( desc.rt.scene().registry(), desc.rt.components(), std::move( desc.start ), [ &rt = desc.rt ] { rt.clear_scene(); } ),
          m_game( desc.rt.device(), desc.rt.scene().registry(), m_play )
    {
    }

    void play_controller::start()
    {
        if( m_console.clear_on_play() )
        {
            m_log.clear();
        }
        m_scene.undo().set_recording( false );   // プレイしている間の変化は記録しない(停止で戻る)
        if( auto started = m_play.play( m_selected ); !started )
        {
            log_error( "再生できません: {}", started.error().message );
            m_scene.undo().set_recording( true );
            return;
        }
        m_game.reset();
        m_shell.show_panel( panels::game );
        m_game.set_input_active( true );   // 押してすぐ操作できる
    }

    void play_controller::stop()
    {
        const auto moved = m_play.stop( m_selected );
        m_scene.undo().set_recording( true );
        m_scene.undo().remap( moved );   // 作り直したエンティティに履歴を付け替える
        m_game.reset();
        m_game.set_input_active( false );
    }

    void play_controller::toggle()
    {
        if( m_play.playing() )
        {
            toggle_pause();
            return;
        }
        start();
    }

    void play_controller::toggle_pause()
    {
        if( m_play.playing() )
        {
            m_play.set_paused( m_play.state() == play_state::playing );
        }
    }
}
