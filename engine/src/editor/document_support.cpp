#include "document_support.h"

#include "ne/editor/editor_app.h"

#include "document_kinds.h"
#include "editor_pipeline.h"

#include "ne/editor/user_settings.h"

namespace ne::editor
{
    document_support::document_support( document_support_desc desc )
        : m_rt( desc.rt ),
          m_project( desc.project ),
          m_preview( { .base = std::move( desc.game_pipeline ),
                       .scene_pipeline = []( std::string_view text ) { return editor_pipeline( text ); },
                       .scene_index = view_pipelines::scene,
                       .game_index = view_pipelines::game,
                       .report_index = 1 } ),   // レポートと GPU 時間はゲームのパネル(パイプラインのワークスペースで見える)
          m_runtime( desc.project.source_assets, m_asset_services, desc.texts ),
          m_languages( std::move( desc.languages ) ),
          m_strings_usage( desc.project.source_assets, desc.project.code_folders, &desc.rt.jobs() ),
          m_preview_targets( desc.rt.device(), "editor_material_preview" ),
          m_audio( desc.audio_output )
    {
        m_audio.load_settings( desc.preview_volume, desc.preview_muted );
        m_audio.set_settings_changed( []( float volume, bool muted ) {
            update_user_settings( [ & ]( user_settings& s ) {
                s.preview_volume = volume;
                s.preview_muted = muted;
            } );
        } );
    }

    void document_support::connect( asset_services asset_access )
    {
        m_asset_services = std::move( asset_access );
        m_runtime.connected();
    }

    void document_support::update()
    {
        if( m_runtime.revision() != m_runtime_revision )
        {
            m_runtime_revision = m_runtime.revision();
            (void)apply_runtime_pipeline( m_runtime, m_preview );
        }
    }

    std::filesystem::path document_support::strings_folder() const
    {
        return m_project.source_assets.empty() ? std::filesystem::path() : m_project.source_assets / "strings";
    }

    void document_support::add_kinds( document_manager& documents, cook_request saved )
    {
        add_document_kinds( documents, { .preview = m_preview,
                                         .runtime = &m_runtime,
                                         .services = &m_asset_services,
                                         .assets = &m_rt.assets(),
                                         .saved = std::move( saved ),
                                         .preview_targets = &m_preview_targets,
                                         .textures = &m_rt.textures(),
                                         .materials = &m_rt.materials(),
                                         .meshes = &m_rt.meshes(),
                                         .jobs = &m_rt.jobs(),
                                         .languages = &m_languages,
                                         .strings_folder = strings_folder(),
                                         .drafts = &m_strings_drafts,
                                         .usage = &m_strings_usage,
                                         .audio = &m_audio } );
    }
}
