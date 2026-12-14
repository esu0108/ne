#include "editor_documents.h"

#include "ne/core/log.h"
#include "ne/core/utf8.h"
#include "ne/scene/scene.h"

#include "asset_path.h"
#include "document_kinds.h"
#include "editor_commands.h"
#include "editor_frame.h"
#include "editor_workspaces.h"

namespace ne::editor
{
    editor_documents::editor_documents( const editor_documents_desc& desc )
        : m_rt( desc.rt ),
          m_ui( desc.ui ),
          m_project( desc.project ),
          m_support( desc.support ),
          m_workspace( { .documents = m_documents,
                         .texts = desc.ui.texts(),
                         .source_root = desc.project.source_assets,
                         .game_files = { &m_ui_path },
                         .code_folders = desc.project.code_folders } ),
          m_ui_path( desc.ui_path ),
          m_documents( { .dock = desc.ui.shell().dock(),
                         .doc = desc.ui.shell().doc(),
                         .input = desc.ui.shell().input(),
                         .root = desc.ui.shell().root(),
                         .texts = desc.ui.texts(),
                         .dialog = desc.ui.dialog(),
                         .clipboard = &desc.ui.clipboard(),
                         .home_panel = std::string( panels::scene ),
                         .workspace = std::string( desc.ui.shell().workspace() ) } ),
          m_scene_doc( { .host = m_documents.host(),
                         .outline = desc.ui.shell().panel_content( panels::hierarchy ),
                         .properties = desc.ui.shell().panel_content( panels::inspector ),
                         .registry = desc.rt.scene().registry(),
                         .components = desc.rt.components(),
                         .assets = &m_support.services(),
                         .selected = desc.selected,
                         .playing = [ this ] { return m_hooks.playing && m_hooks.playing(); },
                         .panels = { std::string( panels::scene ), std::string( panels::game ) },
                         .file = desc.scene_path,
                         .clear_scene = [ &rt = desc.rt ] { rt.clear_scene(); },
                         .wanted = desc.scene_wanted } ),
          m_title( desc.title )
    {
        m_documents.attach( m_scene_doc, workspaces::scene );
        m_support.audio().set_playing_query( [ this ] { return m_hooks.playing && m_hooks.playing(); } );   // プレイしている間は試聴を止める
        m_support.add_kinds(
            m_documents,
            [ this ]( const std::filesystem::path& file ) {
                // 変換し直して読み直す(置き場の外のファイルや、まだ結び付けていなければ頼めない)
                return m_hooks.cook && m_hooks.cook( asset_path::of_file( m_project.source_assets, file ) );
            } );
    }

    void editor_documents::open( std::string_view asset_type, const std::filesystem::path& file, std::string_view anchor )
    {
        if( const std::string_view target = m_documents.workspace_of( asset_type ); !target.empty() )
        {
            enter( target );
        }
        (void)m_documents.open( asset_type, file, anchor );
    }

    void editor_documents::open_asset( const asset::asset_entry& entry )
    {
        if( m_project.source_assets.empty() )
        {
            log_warning( "元のアセットのフォルダが分からないので開けません: {}", entry.source );
            return;
        }
        open( document_kind_of( entry ), m_project.source_assets / utf8_to_path( entry.source ), {} );
    }

    void editor_documents::switch_to( std::string_view name )
    {
        enter( name );
        open_workspace_files( m_documents, m_ui.shell().workspace(),
                              { .pipeline = m_support.runtime_settings().pipeline_file(),
                                .ui = m_ui_path,
                                .strings = m_support.strings_folder(),
                                .runtime = m_support.runtime_settings().file() } );   // ランタイム設定のパイプライン・UI・文字の表・ランタイム設定
    }

    void editor_documents::enter( std::string_view name )
    {
        m_ui.shell().set_workspace( name );               // 配置を替えてから
        m_documents.set_workspace( m_ui.shell().workspace() );   // 選んでいる対象をそのワークスペースのものに(知らない名前なら今のまま)
    }

    void editor_documents::process( const editor_frame& frame )
    {
        m_documents.process( frame );   // 開いている対象の中身(シーンはヒエラルキーとインスペクタ)
        m_support.audio().update();
        for( const document_link& link : m_documents.take_links() )
        {
            open( link.asset_type, link.file, link.anchor );
        }
    }

    void editor_documents::choose_history( const platform::input_state& input )
    {
        editor_shell& shell = m_ui.shell();
        if( shell.root().popup_open() )
        {
            return;
        }
        for( const platform::pointer_event& p : input.pointer_events )
        {
            if( p.down )
            {
                m_workspace.panel_pressed( shell.dock().panel_at( p.position ) );
            }
        }
    }

    edit_history& editor_documents::current_history( edit_history& assets ) { return m_workspace.current_history( assets ); }

    void editor_documents::show_history( const edit_history& history )
    {
        const text_catalog& texts = m_ui.texts();
        const std::string back = history.undo_name();
        const std::string forward = history.redo_name();
        m_ui.shell().set_undo_state( back.empty() ? std::string() : texts.format( "menu.undo_named", back ),
                                     forward.empty() ? std::string() : texts.format( "menu.redo_named", forward ) );
    }

    void editor_documents::show_state( const editor_commands& commands )
    {
        editor_shell& shell = m_ui.shell();
        shell.set_document_status( m_documents.status() );
        const editor_document* target = m_documents.active();
        shell.set_document_commands( { .save = commands.enabled( editor_command::save_document ),
                                       .save_all = commands.enabled( editor_command::save_all_documents ),
                                       .revert = commands.enabled( editor_command::revert_document ),
                                       .save_target = target != nullptr ? target->title() : std::string() } );
        for( const workspace_info& w : workspace_table() )
        {
            shell.set_workspace_modified( w.id, m_documents.modified_in( w.id ) );
        }
        std::string title = m_documents.any_modified() ? "● " + m_title : m_title;
        if( title != m_shown_title )
        {
            m_shown_title = std::move( title );
            m_rt.window().set_title( m_shown_title );
        }
    }
}
