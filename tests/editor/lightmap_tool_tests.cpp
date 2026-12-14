// ライトマップのツール(editor::lightmap_tool): 静的な物に割り当てて lightmap_instance を書き、シーンのビューにベイクを頼み、
// 届いたページをシーンの隣の .nlmap に書いて変換を頼み、変換し終えたら scene::lightmaps::data に入れる

#include "ne/app/lightmap_module.h"
#include "ne/asset/asset_database.h"
#include "ne/asset/lightmap_file.h"
#include "ne/asset/meta_file.h"
#include "ne/job/job.h"
#include "ne/render/gpu_mesh.h"
#include "ne/render/mesh_assets.h"
#include "ne/render/gpu_texture.h"
#include "ne/scene/components.h"
#include "ne/scene/scene.h"
#include "support/fake_rhi.h"
#include "support/read_file.h"
#include "support/test_assets.h"

#include "editor/lightmap_tool.h"

#include <doctest/doctest.h>

#include <string>
#include <thread>
#include <vector>

using namespace ne;

namespace
{
    namespace lmf = asset::lightmap_format;

    struct lightmap_fixture
    {
        lightmap_fixture()
        {
            folder.add_floor_mesh( guid{ 0, 1 }, 1.0f, 0.0f, true );   // ライトマップの UV のある床
            folder.finish();
            database.emplace( asset::asset_database::load( folder.path() ).value() );
            meshes.emplace( *device, *database, *jobs );
            scene::register_components( components );
            app::register_lightmap_components( components );
            components.types().asset_loader<render::gpu_lightmap>( [ this ]( const guid& id ) {
                loaded.push_back( id );
                return render::lightmap_asset();
            } );
            floor = meshes->load( guid{ 0, 1 } );
            while( meshes->loading_count() > 0 )
            {
                meshes->update();
                std::this_thread::yield();
            }
            meshes->update();
        }

        ~lightmap_fixture()
        {
            world.registry().clear();
            floor = {};
        }

        entt::entity add_floor( float x, bool is_static = true )
        {
            entt::registry& registry = world.registry();
            const entt::entity e = registry.create();
            registry.emplace<scene::transform>( e, scene::transform{ .position = glm::vec3( x, 0.0f, 0.0f ) } );
            registry.emplace<scene::mesh_renderer>( e, scene::mesh_renderer{ .mesh = floor, .static_object = is_static } );
            world.update_world_transforms();
            return e;
        }

        editor::lightmap_tool make_tool()
        {
            return editor::lightmap_tool( { .registry = world.registry(),
                                            .components = components,
                                            .source_root = sources.path(),
                                            .cook = [ this ]( std::string_view source ) { cooked.emplace_back( source ); return true; },
                                            .max_silent_frames = 3,
                                            .max_waiting_frames = 3 } );
        }

        // 描き終えた 1 フレーム分の結果(ビューによらない frame_outputs)
        static std::vector<app::render_result> rendered( std::vector<render::lightmap_bake_result> results )
        {
            std::vector<app::render_result> out( 1 );
            out[ 0 ].frame_outputs.get<render::lightmap_bake_results>().results = std::move( results );
            return out;
        }

        static render::lightmap_page_values page( u32 index, u32 resolution )
        {
            return { .page = index,
                     .resolution = resolution,
                     .color = std::vector<std::byte>( lmf::color_page_bytes( resolution ), static_cast<std::byte>( index + 1 ) ),
                     .direction = std::vector<std::byte>( lmf::direction_page_bytes( resolution, lmf::direction_encoding::rgba8 ), std::byte{ 0x80 } ) };
        }

        test::asset_folder folder;
        test::temp_folder sources;
        std::optional<asset::asset_database> database;
        std::unique_ptr<job::scheduler> jobs = job::scheduler::create( { .worker_threads = 2 } ).value();
        std::unique_ptr<rhi::device> device = test::create_fake_device();
        std::optional<render::mesh_assets> meshes;
        asset::asset<render::gpu_mesh> floor;
        scene::component_registry components;
        scene::scene world;
        std::vector<std::string> cooked;
        std::vector<guid> loaded;
    };
}

TEST_CASE_FIXTURE( lightmap_fixture, "割り当てて lightmap_instance を書き、頼みをビューに入れ、届いたページを .nlmap に書いて変換し、data に入れる" )
{
    const entt::entity a = add_floor( 0.0f );
    const entt::entity b = add_floor( 4.0f );
    const entt::entity moving = add_floor( 8.0f, false );
    entt::registry& registry = world.registry();
    registry.emplace<scene::lightmap_instance>( moving );   // 前の割り当て(外れる)

    editor::lightmap_tool tool = make_tool();
    REQUIRE( tool.available() );
    CHECK_FALSE( tool.start( std::filesystem::temp_directory_path() / "elsewhere.nscene" ) );   // 元のアセットのフォルダの外

    const auto plan = tool.start( sources.path() / "levels" / "first.nscene" );
    REQUIRE( plan );
    CHECK( plan->file == sources.path() / "levels" / "first.nlmap" );
    CHECK( plan->targets == 2 );
    CHECK( plan->pages == 1 );
    CHECK( tool.baking() );
    CHECK_FALSE( registry.all_of<scene::lightmap_instance>( a ) );   // 書くのはベイクした結果と一緒(変換し終えてから)
    CHECK_FALSE( registry.all_of<scene::lightmap_instance>( b ) );
    CHECK( registry.all_of<scene::lightmap_instance>( moving ) );
    const auto holders = registry.view<scene::lightmaps>();   // 設定が無かったので「Lightmaps」を作った
    REQUIRE( holders.size() == 1 );
    CHECK( registry.get<scene::entity_name>( holders.front() ).value == "Lightmaps" );

    // 頼みをビューに入れる(割り当てと同じ)
    render::view_parameters parameters;
    CHECK( tool.update( {}, parameters ) );
    const render::lightmap_bake* bake = parameters.find<render::lightmap_bake>();
    REQUIRE( bake != nullptr );
    REQUIRE( bake->targets.size() == 2 );
    CHECK( bake->page_count == 1 );
    CHECK( bake->page_resolution == 1024 );
    const std::vector<render::lightmap_bake_target> baked_targets = bake->targets;
    const u64 request = bake->request;

    // 待つ → 進む → 終わり(ページの値)
    render::view_parameters next;
    CHECK( tool.update( rendered( { { .request = request, .state = render::lightmap_bake_state::waiting, .page_count = 1 } } ), next ) );
    CHECK( tool.update( rendered( { { .request = request + 99, .state = render::lightmap_bake_state::failed } } ), next ) );   // 別の頼み
    CHECK( tool.update( rendered( { { .request = request, .state = render::lightmap_bake_state::baking, .page_count = 1, .progress = 0.5f } } ), next ) );
    CHECK( tool.progress() == doctest::Approx( 0.5f ) );
    CHECK_FALSE( tool.update( rendered( { { .request = request,
                                            .state = render::lightmap_bake_state::finished,
                                            .page_count = 1,
                                            .progress = 1.0f,
                                            .values = page( 0, 1024 ) } } ),
                              next ) );
    CHECK_FALSE( tool.baking() );

    REQUIRE( cooked == std::vector<std::string>{ "levels/first.nlmap" } );
    const std::vector<std::byte> bytes = test::read_file( plan->file );
    const auto file = asset::lightmap_file_view::open( bytes );
    REQUIRE( file );
    CHECK( file->info().page_count == 1 );
    CHECK( file->info().resolution == 1024 );
    CHECK( file->info().direction == lmf::direction_encoding::rgba8 );
    CHECK( file->color( 0 )[ 0 ] == std::byte{ 1 } );
    const auto meta = asset::meta_file::load( asset::meta_path_for( plan->file ) );
    REQUIRE( meta );
    CHECK( meta->type() == "lightmaps" );

    tool.assets_cooked( std::vector<asset::asset_entry>{ { .id = guid{ 5, 5 } } } );   // 別のもの
    CHECK( loaded.empty() );
    CHECK_FALSE( registry.all_of<scene::lightmap_instance>( a ) );
    tool.assets_cooked( std::vector<asset::asset_entry>{ { .id = meta->id() } } );
    CHECK( loaded == std::vector<guid>{ meta->id() } );
    REQUIRE( registry.all_of<scene::lightmap_instance>( a ) );
    REQUIRE( registry.all_of<scene::lightmap_instance>( b ) );
    CHECK_FALSE( registry.all_of<scene::lightmap_instance>( moving ) );
    const glm::vec4 at_a = registry.get<scene::lightmap_instance>( a ).scale_offset;
    const glm::vec4 at_b = registry.get<scene::lightmap_instance>( b ).scale_offset;
    CHECK( at_a != at_b );
    CHECK( ( ( baked_targets[ 0 ].scale_offset == at_a && baked_targets[ 1 ].scale_offset == at_b ) ||
             ( baked_targets[ 0 ].scale_offset == at_b && baked_targets[ 1 ].scale_offset == at_a ) ) );

    // ベイクし直すと同じメタファイル(同じ GUID)。設定を変えても、やめれば前の割り当てのまま
    registry.get<scene::lightmaps>( holders.front() ).texels_per_meter = 5.0f;
    registry.get<scene::lightmaps>( holders.front() ).page_resolution = 4096;
    REQUIRE( tool.start( sources.path() / "levels" / "first.nscene" ) );
    CHECK( registry.view<scene::lightmaps>().size() == 1 );
    CHECK( registry.get<scene::lightmap_instance>( a ).scale_offset == at_a );
    tool.cancel();
    CHECK( registry.get<scene::lightmap_instance>( a ).scale_offset == at_a );
}

TEST_CASE_FIXTURE( lightmap_fixture, "失敗・やめる・結果が届かない・待ち続けると、ベイクをやめる。物が無ければ始めない" )
{
    editor::lightmap_tool tool = make_tool();
    const std::filesystem::path scene_file = sources.path() / "first.nscene";
    CHECK_FALSE( tool.start( scene_file ) );   // ライトマップを使う物が無い
    add_floor( 0.0f );

    render::view_parameters parameters;
    REQUIRE( tool.start( scene_file ) );
    (void)tool.update( {}, parameters );
    const u64 request = parameters.find<render::lightmap_bake>()->request;
    CHECK_FALSE( tool.update( rendered( { { .request = request, .state = render::lightmap_bake_state::failed, .error = "DXR" } } ), parameters ) );
    CHECK_FALSE( tool.baking() );

    REQUIRE( tool.start( scene_file ) );
    tool.cancel();
    CHECK_FALSE( tool.baking() );
    CHECK_FALSE( tool.update( {}, parameters ) );

    REQUIRE( tool.start( scene_file ) );
    for( int i = 0; i < 3; ++i )
    {
        CHECK( tool.update( {}, parameters ) );
    }
    CHECK_FALSE( tool.update( {}, parameters ) );   // 届かない
    CHECK_FALSE( tool.baking() );

    REQUIRE( tool.start( scene_file ) );
    render::view_parameters current;
    (void)tool.update( {}, current );
    const u64 again = current.find<render::lightmap_bake>()->request;
    bool stopped = false;
    for( int i = 0; i < 6 && !stopped; ++i )
    {
        stopped = !tool.update( rendered( { { .request = again, .state = render::lightmap_bake_state::waiting, .page_count = 1 } } ), current );
    }
    CHECK( stopped );   // 加速構造を待ち続けた
    CHECK( cooked.empty() );
}
