// エディタの画面(ne/editor/editor_app.h): ゲームの定義にツールの描画の機能を足す

#include "editor/editor_pipeline.h"
#include "ne/app/standard_pipeline.h"
#include "ne/editor/editor_app.h"
#include "ne/render/render_feature.h"
#include "ne/render/render_pipeline.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <vector>

using namespace ne;

namespace
{
    // 定義の並び(フェーズと種類)
    std::vector<std::string> types_of( std::string_view text )
    {
        auto desc = render::render_pipeline_desc::parse( text );
        REQUIRE( desc );
        std::vector<std::string> types;
        for( const auto& e : desc.value().entries )
        {
            types.push_back( e.type );
        }
        return types;
    }

    std::ptrdiff_t index_of( const std::vector<std::string>& types, std::string_view type )
    {
        return std::ranges::find( types, type ) - types.begin();
    }
}

TEST_CASE( "editor_pipeline: 標準の定義に ne.pick・ne.environment_capture・ne.outline を足す(debug_draw と ui はもうある)" )
{
    const auto text = editor::editor_pipeline( app::standard_pipeline );
    REQUIRE( text );
    const auto types = types_of( text.value() );
    const auto game = types_of( app::standard_pipeline );
    CHECK( types.size() == game.size() + 3 );
    CHECK( index_of( types, "ne.pick" ) == index_of( types, "ne.reflections" ) + 1 );   // after_opaque の最後
    CHECK( index_of( types, "ne.environment_capture" ) + 1 == index_of( types, "ne.bloom" ) );   // transparent の最後(ポストプロセスの前)
    CHECK( index_of( types, "ne.outline" ) + 1 == index_of( types, "ne.debug_draw" ) );   // 線の前
    CHECK( index_of( types, "ne.debug_draw" ) < index_of( types, "ne.output" ) );
    CHECK( std::ranges::count( types, "ne.ui" ) == 1 );

    const auto again = editor::editor_pipeline( text.value() );   // 2 度足さない
    REQUIRE( again );
    CHECK( types_of( again.value() ) == types );
}

TEST_CASE( "editor_pipeline: ツールの機能の無い定義には、フェーズの決まった場所に全部足す" )
{
    const auto text = editor::editor_pipeline( "opaque opaque ne.gbuffer\nlighting lighting ne.lighting\noutput output ne.output\n" );
    REQUIRE( text );
    CHECK( types_of( text.value() ) ==
           std::vector<std::string>{ "ne.gbuffer", "ne.pick", "ne.lighting", "ne.environment_capture", "ne.outline", "ne.debug_draw", "ne.output" } );
    CHECK( text.value().find( "editor_pick" ) != std::string::npos );

    CHECK_FALSE( editor::editor_pipeline( "nowhere x ne.gbuffer" ) );   // 読めない定義
}

TEST_CASE( "editor_runtime_desc: スワップチェーンは UI だけ、シーンのパネル(ビュー 0)はゲームの定義にツールを足したもの、ゲームのパネル(1)はゲームの定義。ツールと UI の機能を登録する。ファイルを落とせる" )
{
    app::runtime_desc game;
    game.window.title = "hello";
    game.pipeline = std::string( app::standard_pipeline );
    bool game_registered = false;
    game.features = [ & ]( render::feature_registry& ) { game_registered = true; };
    game.vsync = false;

    const auto desc = editor::editor_runtime_desc( game );
    REQUIRE( desc );
    CHECK( desc.value().window.title == "hello" );
    CHECK( desc.value().window.accept_files );   // エクスプローラーからアセットを取り込む
    CHECK_FALSE( desc.value().vsync );
    CHECK( desc.value().pipeline == app::ui_pipeline );
    REQUIRE( desc.value().view_pipelines.size() == 4 );
    CHECK( desc.value().view_pipelines[ editor::view_pipelines::scene ] == editor::editor_pipeline( app::standard_pipeline ).value() );
    CHECK( desc.value().view_pipelines[ editor::view_pipelines::game ] == app::standard_pipeline );   // ゲームのパネルはゲームの定義のまま
    CHECK( desc.value().view_pipelines[ editor::view_pipelines::material_preview ] == app::material_preview_pipeline );
    CHECK( desc.value().view_pipelines[ editor::view_pipelines::mesh_preview ] == app::mesh_preview_pipeline );
    render::feature_registry registry;
    desc.value().features( registry );
    CHECK( game_registered );
    for( const std::string_view type : { "ne.pick", "ne.environment_capture", "ne.outline", "ne.debug_draw", "ne.ui", "ne.background", "ne.output", "ne.compose", "ne.material_preview", "ne.mesh_preview",
                                         "ne.environment_background", "ne.tonemap" } )
    {
        CHECK( registry.contains( type ) );
    }
}
