#include "scene_document.h"

#include "ne/core/file.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"
#include "ne/scene/scene_file.h"

#include <format>
#include <system_error>

namespace ne::editor
{
    scene_document::scene_document( entt::registry& registry, const scene::component_registry& components, std::filesystem::path file_path,
                                    std::function<void()> clear_scene )
        : m_registry( registry ),
          m_components( components ),
          m_file( std::move( file_path ) ),
          m_clear_scene( clear_scene ? std::move( clear_scene ) : std::function<void()>( [ &registry ] { registry.clear(); } ) ),
          m_changes( registry, components )
    {
    }

    bool scene_document::exists() const
    {
        std::error_code ec;
        return can_save() && std::filesystem::is_regular_file( m_file, ec );
    }

    result<void> scene_document::open()
    {
        const result<std::string> text = read_text_file( m_file );
        if( !text )
        {
            return text.error();
        }
        m_clear_scene();
        auto loaded = scene::load_scene( *text, m_registry, m_components );
        if( !loaded )
        {
            return make_error( std::format( "シーンのファイルを読めません({}): {}", path_to_utf8( m_file ), loaded.error().message ) );
        }
        for( const std::string& warning : loaded.value().warnings )
        {
            log_warning( "シーン {}: {}", path_to_utf8( m_file.filename() ), warning );
        }
        mark_saved();
        return {};
    }

    result<void> scene_document::save()
    {
        if( !can_save() )
        {
            return make_error( "シーンを保存する場所がありません" );
        }
        const std::string text = scene::save_scene( m_registry, m_components );
        if( auto written = write_file_atomically( m_file, text ); !written )
        {
            return written.error();
        }
        m_saved = text;
        m_modified = false;
        m_pending = false;
        m_changes.clear();
        return {};
    }

    void scene_document::mark_saved()
    {
        m_saved = scene::save_scene( m_registry, m_components );
        m_modified = false;
        m_pending = false;
        m_changes.clear();
    }

    void scene_document::update( float delta_time, bool watching )
    {
        if( !watching )
        {
            m_watching = false;
            m_changes.clear();
            return;
        }
        if( !m_watching )
        {
            m_watching = true;   // プレイを終えた(シーンを戻した): 比べ直す
            m_pending = true;
            m_since_check = check_interval;
        }
        if( !m_changes.empty() )
        {
            m_pending = true;
            m_changes.clear();
        }
        m_since_check += delta_time;
        if( m_pending && m_since_check >= check_interval )
        {
            compare();
        }
    }

    void scene_document::check_now()
    {
        m_changes.clear();
        compare();
    }

    void scene_document::compare()
    {
        m_modified = scene::save_scene( m_registry, m_components ) != m_saved;
        m_pending = false;
        m_since_check = 0.0f;
    }
}
