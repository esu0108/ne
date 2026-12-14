#pragma once

// レンダーパイプラインの編集のテストの共通(pipeline_document_tests.cpp・pipeline_outline_tests.cpp)

#include "editor/pipeline_document.h"
#include "editor/editor_theme.h"
#include "editor/feature_catalog.h"
#include "editor/feature_picker.h"
#include "editor/pipeline_model.h"
#include "editor/pipeline_preview.h"
#include "editor/pipeline_workspace.h"
#include "ne/app/pipeline_file.h"
#include "ne/app/standard_pipeline.h"
#include "ne/editor/editor_texts.h"
#include "ne/editor/selection.h"
#include "ne/ui/icons.h"
#include "support/editor_host_fixture.h"
#include "support/temp_folder.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::test;
using render::render_phase;

namespace
{
    constexpr std::string_view game_text = "opaque opaque ne.gbuffer\n"
                                           "lighting lighting ne.lighting\n"
                                           "output tonemap ne.tonemap mode=neutral\n";

    inline std::vector<std::string> ids( const editor::pipeline_model& m )
    {
        std::vector<std::string> out;
        for( const auto& e : m.desc().entries )
        {
            out.push_back( e.id );
        }
        return out;
    }

    // 描画スレッドの代わりに、レポートを作る
    inline app::pipeline_report make_report( const editor::pipeline_model& model, u32 index = 0 )
    {
        app::pipeline_report r{ .pipeline = index };
        for( const auto& e : model.desc().entries )
        {
            render::feature_info info{ .phase = e.phase, .id = e.id, .type = e.type };
            if( e.type == "ne.tonemap" )
            {
                const auto set = [ & ]( std::string_view name ) {
                    return std::ranges::any_of( e.parameters, [ & ]( const auto& p ) { return p.name == name; } );
                };
                const auto value = [ & ]( std::string_view name, std::string fallback ) {
                    for( const auto& p : e.parameters )
                    {
                        if( p.name == name )
                        {
                            return p.value;
                        }
                    }
                    return fallback;
                };
                info.parameters.push_back( { .name = "mode", .type = render::parameter_type::choice, .min = 0, .max = 1, .choices = { "aces", "neutral" },
                                             .value = value( "mode", "aces" ), .set = set( "mode" ) } );
                info.parameters.push_back( { .name = "exposure", .type = render::parameter_type::real, .min = 0, .max = 4, .value = value( "exposure", "1" ),
                                             .set = set( "exposure" ) } );
                info.parameters.push_back( { .name = "dither", .type = render::parameter_type::boolean, .min = 0, .max = 1, .value = value( "dither", "true" ),
                                             .set = set( "dither" ) } );
                info.parameters.push_back( { .name = "tint", .type = render::parameter_type::color, .min = 0, .max = 2, .value = value( "tint", "1,1,1" ),
                                             .set = set( "tint" ) } );
            }
            r.features.push_back( std::move( info ) );
        }
        r.features.push_back( { .phase = render_phase::output, .id = "editor_outline", .type = "ne.outline" } );
        r.types = { { "ne.bloom", { render_phase::post_process } },     { "ne.gbuffer", { render_phase::opaque } },
                    { "ne.lighting", { render_phase::lighting } },        { "ne.outline", { render_phase::output } },
                    { "ne.pick", render::render_phase_set::all() },       { "ne.tonemap", { render_phase::output } },
                    { "test.anywhere", render::render_phase_set::all() } };
        r.graph.resources = { { .name = "scene_color" }, { .name = "back", .imported = true } };
        r.graph.passes = { { .name = "gbuffer", .scope = "opaque", .writes = { 0 } },
                           { .name = "lighting", .scope = "lighting", .reads = { 0 }, .writes = { 0 } },
                           { .name = "outline", .scope = "editor_outline", .reads = { 0 } },
                           { .name = "unused", .scope = "lighting", .culled = true },
                           { .name = "tonemap", .scope = "tonemap", .reads = { 0 }, .writes = { 1 } } };
        r.timings = { { .name = "gbuffer", .scope = "opaque", .milliseconds = 1.5f, .start_ms = 0.0f },
                      { .name = "lighting", .scope = "lighting", .milliseconds = 0.75f, .start_ms = 1.5f },
                      { .name = "tonemap", .scope = "tonemap", .milliseconds = 0.25f, .start_ms = 2.25f } };
        return r;
    }
}


namespace
{
    struct document_fixture : editor_host_fixture
    {
        // 上にタブの中身(1200 × 420)、下に GPU プロファイラのパネルの中身(1200 × 280)
        document_fixture() : editor_host_fixture( { .viewport = glm::vec2( 1200.0f, 700.0f ), .view_size = glm::vec2( 1200.0f, 420.0f ) } )
        {
            doc.edit_layout( doc.root() ).direction = ui::flex_direction::column;
            ui::layout_style column;
            column.direction = ui::flex_direction::column;
            column.width = ui::length::px( 1200.0f );
            column.height = ui::length::px( 280.0f );
            profiler_box = doc.create( doc.root(), column );
            pipelines.emplace( doc, input, profiler_box, texts );
        }
        ~document_fixture() override
        {
            document.reset();
            pipelines.reset();
        }

        editor::pipeline_document& open( std::filesystem::path path = {}, editor::editor_runtime_settings* runtime = nullptr )
        {
            document = std::make_unique<editor::pipeline_document>( editor::pipeline_document_desc{
                .host = host, .panel = "doc.1", .file = std::move( path ), .text = std::string( game_text ), .preview = preview, .runtime = runtime } );
            document->set_active( true );
            frame();
            deliver();
            return *document;
        }

        // 描画スレッドの代わりに、今映している定義からレポートを作って届ける(最後の頼みの tag で。measured なら測ったレポート)
        // measured が無ければ、最後の頼みが測る頼みかどうかに合わせる
        void deliver( std::optional<bool> measured = std::nullopt )
        {
            editor::pipeline_model shown;
            REQUIRE( shown.load( preview.shown() ) );
            std::vector<app::pipeline_report> reports{ make_report( shown ) };
            reports[ 0 ].measured = measured.value_or( last_query.measure );
            reports[ 0 ].tag = reports[ 0 ].measured ? last_measure.tag : last_query.tag;
            app::frame_packet packet;
            preview.exchange( packet, reports );
            note( packet );
            frame();
            frame();
        }

        void note( const app::frame_packet& packet )
        {
            if( packet.pipeline_query )
            {
                last_query = *packet.pipeline_query;
                ++queries;
                if( last_query.measure )
                {
                    last_measure = last_query;
                    ++measures;
                }
            }
        }

        editor::editor_document* current_tab() override { return document.get(); }

        // GPU プロファイラはタブの前に動かす(editor_app と同じ)。描画スレッドへの頼みはタブの後に受け取る
        void process_tab( const editor::editor_frame& f ) override
        {
            if( document )
            {
                pipelines->process( f.raw, 1.0f, f.delta_time, document.get() );
                document->process( f );
                document->update( f.delta_time );
                document->history().update( f.raw.buttons_down.any() || document->interacting() );
            }
            app::frame_packet packet;
            preview.exchange( packet, {} );
            note( packet );
            if( !packet.pipeline_rebuilds.empty() || !packet.pipeline_parameters.empty() )
            {
                last_packet = std::move( packet );
            }
        }

        // スクロールする先祖の中で見えるようにずらす(左の列はフェーズが多く、タブの高さに入りきらない)
        void reveal( ui::node n )
        {
            for( ui::node p = doc.parent( n ); p.valid(); p = doc.parent( p ) )
            {
                if( doc.layout( p ).overflow != ui::overflow::scroll )
                {
                    continue;
                }
                const ui::rect area = doc.bounds( p );
                const ui::rect r = doc.bounds( n );
                if( r.min.y < area.min.y || r.max.y > area.max.y )
                {
                    // 見えるところまでだけずらす(近くの行も見えたまま)
                    const float by = r.min.y < area.min.y ? r.min.y - area.min.y - 4.0f : r.max.y - area.max.y + 4.0f;
                    doc.set_scroll( p, doc.scroll( p ) + glm::vec2( 0.0f, by ) );
                    doc.update( viewport, 1.0f, 0.0f );
                }
                return;
            }
        }

        glm::vec2 center( ui::node n )
        {
            reveal( n );
            const ui::rect r = doc.bounds( n );
            return ( r.min + r.max ) * 0.5f;
        }
        glm::vec2 left_of( ui::node n )
        {
            reveal( n );
            const ui::rect r = doc.bounds( n );
            return glm::vec2( r.min.x + 6.0f, ( r.min.y + r.max.y ) * 0.5f );
        }

        // 開いているメニューの index 番目の行(区切りも数える)を押す
        void choose( ui::context_menu& menu, std::size_t index )
        {
            frame();
            frame();
            REQUIRE( menu.is_open() );
            const ui::rect r = menu.doc().bounds( menu.row( 0, index ) );
            frame( click_at( ( r.min + r.max ) * 0.5f ) );
            frame();
        }

        // 「＋」で開いた機能の選び方の index 番目の行を押す
        void pick( std::size_t index )
        {
            frame();
            frame();
            editor::feature_picker& picker = document->outline().picker();
            REQUIRE( picker.is_open() );
            REQUIRE( picker.row( index ).valid() );
            const ui::rect r = picker.doc().bounds( picker.row( index ) );
            frame( click_at( ( r.min + r.max ) * 0.5f ) );
            frame();
        }

        std::vector<std::string> picker_types()
        {
            const auto types = document->outline().picker().types();
            return { types.begin(), types.end() };
        }

        // 一番上の行から下へ押して動かして離す
        void drag( glm::vec2 from, glm::vec2 to )
        {
            frame( press_at( from ) );
            frame( held_at( from + glm::vec2( 0.0f, 3.0f ) ) );
            frame( held_at( ( from + to ) * 0.5f ) );
            frame( held_at( to ) );
            frame( release_at( to ) );
            frame();
        }

        editor::pipeline_preview preview{ { .base = std::string( game_text ) } };
        temp_folder folder{ "pipeline_document" };
        std::filesystem::path file = folder / "pipelines" / "game.nrp";
        ui::node profiler_box;
        std::optional<editor::pipeline_workspace> pipelines;   // GPU プロファイラ
        editor::pipeline_timeline& profiler() { return pipelines->profiler(); }
        std::unique_ptr<editor::pipeline_document> document;
        app::frame_packet last_packet;
        app::pipeline_request last_query;   // 最後に頼まれたレポート
        int queries = 0;                     // レポートを頼まれた数
        app::pipeline_request last_measure;  // 最後の測る頼み
        int measures = 0;                    // 測る頼みの数
    };
}
