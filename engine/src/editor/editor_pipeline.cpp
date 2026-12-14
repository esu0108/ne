#include "editor_pipeline.h"

#include "ne/app/standard_pipeline.h"
#include "ne/editor/editor_app.h"
#include "ne/render/builtin_features.h"
#include "ne/render/render_pipeline.h"
#include "ne/ui/render_feature.h"

#include <algorithm>
#include <utility>

namespace ne::editor
{
    namespace
    {
        using render::render_phase;
        using pipeline_entry = render::render_pipeline_desc::entry;

        constexpr std::array<editor_feature, 4> features = {
            editor_feature{ .phase = render_phase::after_opaque, .id = "editor_pick", .type = "ne.pick" },
            editor_feature{ .phase = render_phase::transparent, .id = "editor_environment_capture", .type = "ne.environment_capture" },
            editor_feature{ .phase = render_phase::output, .id = "editor_outline", .type = "ne.outline", .before = { "ne.debug_draw", "ne.output" } },
            editor_feature{ .phase = render_phase::output, .id = "editor_debug_draw", .type = "ne.debug_draw", .before = { "ne.output", {} } },
        };

        // 種類が無ければ足す。同じフェーズの before の種類のうち最初のものの前、無ければそのフェーズの最後(次のフェーズの最初の前)
        void add_if_missing( render::render_pipeline_desc& desc, const editor_feature& f )
        {
            std::vector<pipeline_entry>& entries = desc.entries;
            if( std::ranges::any_of( entries, [ & ]( const pipeline_entry& e ) { return e.type == f.type; } ) )
            {
                return;
            }
            auto at = std::ranges::find_if( entries, [ & ]( const pipeline_entry& e ) {
                return e.phase == f.phase && std::ranges::any_of( f.before, [ & ]( std::string_view b ) { return !b.empty() && b == e.type; } );
            } );
            if( at == entries.end() )
            {
                at = std::ranges::find_if( entries, [ & ]( const pipeline_entry& e ) { return e.phase > f.phase; } );
            }
            entries.insert( at, pipeline_entry{ .phase = f.phase, .id = std::string( f.id ), .type = std::string( f.type ) } );
        }
    }

    std::span<const editor_feature> editor_features() noexcept { return features; }

    bool is_editor_feature_type( std::string_view type ) noexcept
    {
        // シーンのパネルに足すツールと、マテリアルのタブの球・メッシュのタブの確認
        for( const render::feature_type* t :
             { &render::builtin::pick, &render::builtin::outline, &render::builtin::environment_capture, &render::builtin::material_preview,
               &render::builtin::mesh_preview } )
        {
            if( t->name == type )
            {
                return true;
            }
        }
        return false;
    }

    render::render_phase_set allowed_phases( std::span<const render::feature_type_info> types, std::string_view type ) noexcept
    {
        const auto it = std::ranges::find( types, type, &render::feature_type_info::name );
        return it != types.end() ? it->phases : render::render_phase_set::all();
    }

    result<std::string> editor_pipeline( std::string_view game_pipeline )
    {
        auto desc = render::render_pipeline_desc::parse( game_pipeline );
        if( !desc )
        {
            return desc.error();
        }
        for( const editor_feature& f : features )
        {
            add_if_missing( desc.value(), f );
        }
        return desc.value().to_text();
    }

    result<app::runtime_desc> editor_runtime_desc( const app::runtime_desc& game )
    {
        auto pipeline = editor_pipeline( game.pipeline );
        if( !pipeline )
        {
            return pipeline.error();
        }
        app::runtime_desc desc = game;
        desc.window.accept_files = true;   // エクスプローラーからアセットを取り込む(アセットのパネル)
        desc.pipeline = std::string( app::ui_pipeline );                    // スワップチェーン: エディタの UI(シーンのパネルは画像)
        desc.view_pipelines = { std::move( pipeline.value() ), game.pipeline, std::string( app::material_preview_pipeline ),
                                std::string( app::mesh_preview_pipeline ) };   // view_pipelines の番号の順
        desc.features = [ game_features = game.features ]( render::feature_registry& registry ) {
            if( game_features )
            {
                game_features( registry );
            }
            app::register_ui_features( registry );
            app::register_material_preview_features( registry );   // ゲームが登録していなくても描けるように
            app::register_mesh_preview_features( registry );
            registry.add( render::builtin::pick );
            registry.add( render::builtin::environment_capture );
            registry.add( render::builtin::outline );
            registry.add( render::builtin::debug_draw );
        };
        return desc;
    }
}
