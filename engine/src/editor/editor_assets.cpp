#include "editor_assets.h"

#include "ne/app/gpu_work.h"
#include "ne/app/lightmap_module.h"
#include "ne/editor/asset_placement.h"
#include "ne/asset/source_types.h"
#include "ne/core/log.h"
#include "ne/platform/file_dialog.h"
#include "ne/platform/platform.h"
#include "ne/render/material_assets.h"
#include "ne/render/mesh_assets.h"
#include "ne/scene/hierarchy.h"
#include "ne/scene/scene.h"

#include "editor_workspaces.h"
#include "scene_viewport.h"

#if NE_EDITOR_COOK_GPU
#include "ne/cook/gpu_environment_baker.h"
#endif

#include <optional>
#include <string>

namespace ne::editor
{
    namespace
    {
        // 環境のベイク(Windows のエディタは GPU。シェーダーは隣の shaders/ne_cook.*.cso)。
        // ベイクできないビルドでは無し(環境は次のビルドで変換する)
#if NE_EDITOR_COOK_GPU
        // エディタのデバイスで動かす runner: 描画スレッドに記録させ(app::gpu_work。compute キュー)、GPU が終えるまで待つ
        class runtime_gpu_runner final : public cook::gpu_runner
        {
        public:
            explicit runtime_gpu_runner( app::runtime& rt ) : m_rt( rt ) {}

            result<rhi::device*> device() override { return &m_rt.device(); }

            result<void> run( function_ref<void( rhi::command_context& )> record ) override
            {
                if( !m_rt.gpu_work().run( [ & ]( rhi::command_context& commands ) { record( commands ); } ) )
                {
                    return make_error( "エディタを終えるので、GPU の作業をやめました" );
                }
                return {};
            }

        private:
            app::runtime& m_rt;
        };
#endif

        asset_cooker::baker_factory environment_baker_factory( [[maybe_unused]] app::runtime& rt )
        {
#if NE_EDITOR_COOK_GPU
            return [ &rt ] { return cook::make_gpu_environment_baker( platform::executable_directory() / "shaders", std::make_unique<runtime_gpu_runner>( rt ) ); };
#else
            return {};
#endif
        }
    }

    namespace
    {
        // アセットのパネルで削除したものの退避の場所: <プロジェクト>/out/editor_trash(元のアセットのフォルダの親をプロジェクトとみなす。
        // out はビルドの出力先なので変換されず、リポジトリにも入らない。元ファイルと同じドライブなので動かすだけで済む)
        std::filesystem::path asset_trash_directory( const std::filesystem::path& source_assets )
        {
            if( source_assets.empty() )
            {
                return {};
            }
            std::filesystem::path assets = source_assets.lexically_normal();
            if( !assets.has_filename() )
            {
                assets = assets.parent_path();   // 終わりの区切り
            }
            return assets.parent_path() / "out" / "editor_trash";
        }
    }

    editor_assets::editor_assets( app::runtime& rt, editor_ui& editor_widgets, const editor_project& opened_project, editor_documents& documents )
        : m_rt( rt ),
          m_ui( editor_widgets ),
          m_project( opened_project ),
          m_documents( documents ),
          m_reloader( opened_project.source_assets ),
          m_cooker( opened_project.source_assets, rt.editable_assets(), editor_widgets.texts(), [ &rt ] { rt.window().wake(); }, environment_baker_factory( rt ) ),
          m_panel( { .doc = editor_widgets.shell().doc(),
                     .input = editor_widgets.shell().input(),
                     .root = editor_widgets.shell().root(),
                     .content = editor_widgets.shell().panel_content( panels::assets ),
                     .texts = editor_widgets.texts(),
                     .assets = &rt.assets(),
                     .clipboard = &editor_widgets.clipboard(),
                     .source_root = opened_project.source_assets,
                     .reveal = []( const std::filesystem::path& file ) { return platform::reveal_in_explorer( file ); },
                     .openable = [ &documents ]( const asset::asset_entry& entry ) { return documents.manager().can_open( document_kind_of( entry ) ); },
                     .choose_imports = [ this ] { return choose_import_files(); },
                     .cook = [ this ]( std::string_view source ) { m_cooker.request( source ); },
                     .workspace = &documents.workspace(),
                     .trash_root = asset_trash_directory( opened_project.source_assets ),
                     .view = editor_widgets.settings().assets_icons ? asset_view::icons : asset_view::tree } )
    {
        m_reloader.attach( rt );       // エディタからプレイするゲームだけが、元のファイルを読み直す
        m_cooker.request_missing();   // 前に取り込んで、変換が終わる前に閉じたものなど
    }

    cook_results editor_assets::take_cooked()
    {
        cook_results results = m_cooker.poll();   // その場で変換し終えたものと、変換している進み具合(並べる前に)
        for( const asset::asset_entry& entry : results.cooked )
        {
            if( entry.type == render::gpu_material::asset_type )
            {
                m_rt.materials().reload( entry.id );   // 保存したマテリアル(描いているものを入れ替える。読んでいなければ何もしない)
            }
            else if( entry.type == render::gpu_mesh::asset_type )
            {
                m_rt.meshes().reload( entry.id );   // 設定を変えて変換し直したメッシュ(メッシュのタブ・シーン。読んでいなければ何もしない)
            }
            else if( entry.type == render::gpu_lightmap::asset_type )
            {
                if( app::lightmap_module* lightmap_module = m_rt.find_module<app::lightmap_module>() )
                {
                    lightmap_module->assets().reload( entry.id );   // ベイクし直したライトマップ(同じ GUID。読んでいなければ何もしない)
                }
            }
        }
        m_panel.cooked( results.cooked );
        const cook_status cooking = m_cooker.status();
        m_ui.shell().set_progress( cooking.active() ? std::optional( cooking.fraction ) : std::nullopt, m_cooker.describe( cooking ) );
        return results;
    }

    void editor_assets::process( const editor_frame& frame )
    {
        m_panel.process( frame );
        if( !m_panel.view_changed() )
        {
            return;
        }
        // 見せ方を設定に残す
        const bool icons = m_panel.view() == asset_view::icons;
        m_ui.settings().assets_icons = icons;
        update_user_settings( [ & ]( user_settings& s ) { s.assets_icons = icons; } );
    }

    void editor_assets::handle_requests( const scene_viewport& viewport, selection& selected )
    {
        entt::registry& registry = m_rt.scene().registry();
        editor_shell& shell = m_ui.shell();
        const std::optional<ui::rect> area = viewport.area();
        for( const asset_request& request : m_panel.requests() )
        {
            if( request.kind == asset_request_kind::open )
            {
                m_documents.open_asset( *request.entry );
                continue;
            }
            const bool drop = request.kind == asset_request_kind::drop;
            const bool on_hierarchy =
                drop && shell.dock().visible( panels::hierarchy ) && shell.dock().content_bounds( panels::hierarchy ).contains( request.position );
            const bool on_scene = drop && area && area->contains( request.position );
            if( ( drop && !on_hierarchy && !on_scene ) || !is_placeable( request.entry ) )
            {
                continue;
            }
            const std::optional<entt::entity> placed = place_asset( registry, m_rt.components(), *request.entry );
            if( !placed )
            {
                log_warning( "{}", m_ui.texts()( "place.no_loader" ) );
                continue;
            }
            if( on_hierarchy && m_documents.scene().hierarchy().place_external( *placed, request.position, selected ) )
            {
                continue;
            }
            (void)scene::move_to_index( registry, *placed, ~0u );   // ルートの最後
            if( on_scene )
            {
                const glm::vec3 point = drop_point( viewport.camera(), request.position - area->min );
                registry.patch<scene::transform>( *placed, [ & ]( scene::transform& t ) { t.position = point; } );
            }
            selected.select( *placed );
        }
    }

    std::vector<std::filesystem::path> editor_assets::choose_import_files() const
    {
        std::string patterns;
        for( const asset::source_type& type : asset::source_types() )
        {
            patterns += patterns.empty() ? "*" : ";*";
            patterns += type.extension;
        }
        const platform::file_filter filters[] = { { .name = m_ui.texts()( "assets.import_filter" ), .patterns = patterns } };
        return platform::choose_files( m_ui.texts()( "assets.import_title" ), filters, m_project.source_assets );
    }
}
