#include "document_kinds.h"

#include "ne/app/pipeline_file.h"

#include "editor_shell.h"
#include "editor_workspaces.h"
#include "input_document.h"
#include "material_document.h"
#include "nss_document.h"
#include "pipeline_document.h"
#include "runtime_settings_document.h"
#include "mesh_document.h"
#include "sound_document.h"
#include "strings_document.h"
#include "ui_layout_document.h"
#include "ui_preview.h"

#include <memory>
#include <utility>

namespace ne::editor
{
    namespace
    {
        result<std::unique_ptr<editor_document>> open_pipeline( const document_open& open, pipeline_preview& preview, editor_runtime_settings* runtime )
        {
            if( open.file.empty() )
            {
                return make_error( "レンダーパイプラインのファイルが指定されていません" );
            }
            auto read = app::read_pipeline_file( open.file );
            if( !read )
            {
                return read.error();
            }
            return std::unique_ptr<editor_document>( std::make_unique<pipeline_document>( pipeline_document_desc{
                .host = open.host, .panel = open.panel, .file = open.file, .text = std::move( read ).value(), .preview = preview, .runtime = runtime } ) );
        }
    }

    namespace
    {
        void open_game_ui( document_manager& documents, const std::filesystem::path& ui_file )
        {
            std::error_code ec;
            if( ui_file.empty() || !std::filesystem::is_regular_file( ui_file, ec ) )
            {
                return;
            }
            if( documents.has_open( ui_asset_type ) && documents.find( ui_file ) == nullptr )
            {
                return;   // ほかの .nui を開いている
            }
            if( !documents.has_open( style_asset_type ) )
            {
                for( const std::filesystem::path& sheet : stylesheets_of( ui_file ) )
                {
                    (void)documents.open( style_asset_type, sheet );
                }
            }
            (void)documents.open( ui_asset_type, ui_file );   // 開くか、開いてあるタブを選ぶ(.nss の後なので .nui が選ばれる)
        }
    }

    void open_workspace_files( document_manager& documents, std::string_view workspace, const workspace_files& files )
    {
        if( workspace == workspaces::pipeline )
        {
            if( !files.pipeline.empty() && !documents.has_open( app::pipeline_asset_type ) )
            {
                (void)documents.open( app::pipeline_asset_type, files.pipeline );
            }
        }
        else if( workspace == workspaces::ui )
        {
            open_game_ui( documents, files.ui );
        }
        else if( workspace == workspaces::localization )
        {
            if( !files.strings.empty() && !documents.has_open( strings_asset_type ) )
            {
                (void)documents.open( strings_asset_type, files.strings );
            }
        }
        else if( workspace == workspaces::runtime )
        {
            if( !files.runtime.empty() && !documents.has_open( asset::runtime_settings_asset_type ) )
            {
                (void)documents.open( asset::runtime_settings_asset_type, files.runtime );
            }
        }
    }

    void add_document_kinds( document_manager& documents, document_kinds_context context )
    {
        documents.add_kind( app::pipeline_asset_type, [ &preview = context.preview, runtime = context.runtime ]( const document_open& open ) {
            return open_pipeline( open, preview, runtime );
        },
        { .neighbor = std::string( panels::game ), .side = ui::dock_side::left, .share = 0.42f, .workspace = std::string( workspaces::pipeline ) } );   // ゲームの左
        documents.add_kind( ui_asset_type, [ sources = ui_preview_sources{ .assets = context.assets, .textures = context.textures, .jobs = context.jobs,
                                                                                        .languages = context.languages != nullptr ? *context.languages : std::vector<std::string>(),
                                                                                        .strings_folder = context.strings_folder,
                                                                                        .drafts = context.drafts } ](
                                               const document_open& open ) -> result<std::unique_ptr<editor_document>> {
            if( open.file.empty() )
            {
                return make_error( "UI のファイルが指定されていません" );
            }
            return std::unique_ptr<editor_document>( std::make_unique<ui_layout_document>(
                ui_layout_document_desc{ .host = open.host, .panel = open.panel, .file = open.file, .sources = sources } ) );
        },
        { .group = "ui", .neighbor = std::string( panels::assets ), .side = ui::dock_side::top, .share = 0.7f, .workspace = std::string( workspaces::ui ) } );   // アセットの上
        documents.add_kind( style_asset_type, []( const document_open& open ) -> result<std::unique_ptr<editor_document>> {
            if( open.file.empty() )
            {
                return make_error( "スタイルシートのファイルが指定されていません" );
            }
            return std::unique_ptr<editor_document>( std::make_unique<nss_document>( nss_document_desc{ .host = open.host, .panel = open.panel, .file = open.file } ) );
        },
        { .group = "ui", .neighbor = std::string( panels::assets ), .side = ui::dock_side::top, .share = 0.7f, .workspace = std::string( workspaces::ui ) } );   // .nui と同じタブの並び
        documents.add_kind( strings_asset_type, [ languages = context.languages != nullptr ? *context.languages : std::vector<std::string>(),
                                                  drafts = context.drafts, usage = context.usage ]( const document_open& open ) -> result<std::unique_ptr<editor_document>> {
            if( open.file.empty() )
            {
                return make_error( "文字の表のフォルダが指定されていません" );
            }
            return std::unique_ptr<editor_document>( std::make_unique<strings_document>(
                strings_document_desc{ .host = open.host, .panel = open.panel, .folder = open.file, .languages = languages, .drafts = drafts, .usage = usage } ) );
        },
        { .neighbor = std::string( panels::assets ), .side = ui::dock_side::top, .share = 0.75f, .workspace = std::string( workspaces::localization ) },   // アセットの上
        strings_folder_of );
        documents.add_kind( input_asset_type, []( const document_open& open ) -> result<std::unique_ptr<editor_document>> {
            if( open.file.empty() )
            {
                return make_error( "入力の割り当てのファイルが指定されていません" );
            }
            return std::unique_ptr<editor_document>( std::make_unique<input_document>( input_document_desc{ .host = open.host, .panel = open.panel, .file = open.file } ) );
        },
        { .neighbor = std::string( panels::game ), .side = ui::dock_side::right, .share = 0.4f, .workspace = std::string( workspaces::input ) } );   // プレイしながら値を見られるようにゲームの右
        documents.add_kind( material_asset_type, [ services = context.services, saved = context.saved, targets = context.preview_targets, textures = context.textures, materials = context.materials ]( const document_open& open ) -> result<std::unique_ptr<editor_document>> {
            if( open.file.empty() )
            {
                return make_error( "マテリアルのファイルが指定されていません" );
            }
            return std::unique_ptr<editor_document>( std::make_unique<material_document>(
                material_document_desc{
                    .host = open.host, .panel = open.panel, .file = open.file, .assets = services, .saved = saved, .targets = targets, .textures = textures, .materials = materials } ) );
        },
        { .neighbor = std::string( panels::assets ), .side = ui::dock_side::top, .share = 0.7f, .workspace = std::string( workspaces::material ) } );   // アセットの上
        if( context.runtime != nullptr )
        {
            documents.add_kind(
                asset::runtime_settings_asset_type,
                [ runtime = context.runtime, services = context.services, saved = context.saved ]( const document_open& open ) -> result<std::unique_ptr<editor_document>> {
                    if( open.file.empty() )
                    {
                        return make_error( "ランタイム設定のファイルが指定されていません" );
                    }
                    return std::unique_ptr<editor_document>( std::make_unique<runtime_settings_document>( runtime_settings_document_desc{
                        .host = open.host, .panel = open.panel, .file = open.file, .runtime = *runtime, .assets = services, .saved = saved } ) );
                },
                { .neighbor = std::string( panels::assets ), .side = ui::dock_side::top, .share = 0.7f, .workspace = std::string( workspaces::runtime ) } );   // アセットの上
        }
        documents.add_kind( sound_asset_type, [ preview = context.audio, saved = context.saved, jobs = context.jobs ]( const document_open& open ) -> result<std::unique_ptr<editor_document>> {
            if( open.file.empty() )
            {
                return make_error( "音のファイルが指定されていません" );
            }
            return std::unique_ptr<editor_document>( std::make_unique<sound_document>(
                sound_document_desc{ .host = open.host, .panel = open.panel, .file = open.file, .preview = preview, .jobs = jobs, .saved = saved } ) );
        },
        { .neighbor = std::string( panels::assets ), .side = ui::dock_side::top, .share = 0.7f, .workspace = std::string( workspaces::audio ) } );   // アセットの上
        documents.add_kind(
            model_document_kind,
            [ assets = context.assets, saved = context.saved, targets = context.preview_targets, textures = context.textures,
              materials = context.materials, meshes = context.meshes, jobs = context.jobs ]( const document_open& open ) -> result<std::unique_ptr<editor_document>> {
                if( open.file.empty() )
                {
                    return make_error( "モデルのファイルが指定されていません" );
                }
                return std::unique_ptr<editor_document>( std::make_unique<mesh_document>( mesh_document_desc{ .host = open.host,
                                                                                                             .panel = open.panel,
                                                                                                             .file = open.file,
                                                                                                             .assets = assets,
                                                                                                             .meshes = meshes,
                                                                                                             .targets = targets,
                                                                                                             .textures = textures,
                                                                                                             .materials = materials,
                                                                                                             .jobs = jobs,
                                                                                                             .saved = saved } ) );
            },
            { .neighbor = std::string( panels::assets ), .side = ui::dock_side::top, .share = 0.7f, .workspace = std::string( workspaces::model ) } );   // アセットの上
    }
}
