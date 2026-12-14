#include "editor_workspace.h"

#include "editor_workspaces.h"

#include "ne/core/log.h"
#include "ne/core/utf8.h"

namespace ne::editor
{
    editor_workspace::editor_workspace( const editor_workspace_desc& desc )
        : m_documents( desc.documents ),
          m_texts( desc.texts ),
          m_source_root( desc.source_root ),
          m_game_files( desc.game_files ),
          m_references( desc.code_folders )
    {
    }

    bool editor_workspace::pinned( const std::filesystem::path& file ) const
    {
        const editor_document* open = m_documents.find( file );
        return open != nullptr && !open->can_move_file();   // プレイしている間のシーン
    }

    bool editor_workspace::release( const std::filesystem::path& file )
    {
        editor_document* open = m_documents.find( file );
        return open == nullptr || m_documents.discard( *open );   // シーンは閉じられない
    }

    void editor_workspace::moved( const asset_moves& moves )
    {
        m_documents.files_moved( m_source_root, moves );
        // ワークスペースが開くゲームのファイル(パイプライン・UI)
        for( std::filesystem::path* file : m_game_files )
        {
            const std::string before = asset_path::of_file( m_source_root, *file );
            if( const std::string after = asset_path::after( moves, before ); !before.empty() && after != before )
            {
                *file = m_source_root / utf8_to_path( after );
            }
        }
        // ゲームのコードが名前で指しているもの: エディタの中では付いていくが、コードは書き換えない
        for( const asset::asset_reference& reference : m_references.references() )
        {
            if( const std::string now = asset_path::after( moves, reference.name ); now != reference.name )
            {
                log_warning( "{}({}): {}", path_to_utf8( reference.file ), reference.line, m_texts.format( "assets.code_reference_moved", reference.name, now ) );
            }
        }
    }

    void editor_workspace::panel_pressed( std::string_view panel )
    {
        if( !panel.empty() )
        {
            m_assets_focused = panel == panels::assets;
        }
    }

    edit_history& editor_workspace::current_history( edit_history& assets ) const
    {
        return m_assets_focused ? assets : m_documents.history();
    }
}
