#include "scene_session.h"

#include "ne/core/log.h"
#include "ne/core/utf8.h"


namespace ne::editor
{
    scene_session::scene_session( scene_session_desc desc )
        : m_registry( desc.registry ),
          m_texts( desc.texts ),
          m_history( desc.history ),
          m_document( desc.registry, desc.components, std::move( desc.file ), std::move( desc.clear_scene ) ),
          m_wanted( desc.wanted )
    {
    }

    result<void> scene_session::open( const std::function<result<void>()>& build )
    {
        if( m_document.exists() )
        {
            if( auto opened = m_document.open(); !opened )
            {
                return opened.error();
            }
        }
        else
        {
            if( build )
            {
                if( auto built = build(); !built )
                {
                    return built.error();
                }
            }
            m_document.mark_saved();
        }
        m_history.reset();   // 開いたシーンから記録する
        return {};
    }

    result<void> scene_session::save( bool playing )
    {
        if( !can_save( playing ) )
        {
            return make_error( std::string( m_texts( "status.cannot_save" ) ) );
        }
        return m_document.save();
    }

    void scene_session::revert( bool playing, selection& selected )
    {
        if( !can_revert( playing ) )
        {
            return;
        }
        if( auto opened = m_document.open(); !opened )
        {
            log_error( "{}", opened.error().message );
        }
        m_history.reset();
        selected.validate( m_registry );
    }

    // --- 毎フレーム ---

    void scene_session::update( float delta_time, bool playing )
    {
        m_document.update( delta_time, !playing );
    }

    std::string scene_session::status() const
    {
        if( m_document.can_save() )
        {
            return m_texts.format( m_document.modified() ? "status.scene_modified" : "status.scene", path_to_utf8( m_document.file().filename() ) );
        }
        return m_wanted ? std::string( m_texts( "status.scene_unsaved" ) ) : std::string();
    }
}
