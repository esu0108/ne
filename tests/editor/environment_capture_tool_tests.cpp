// 環境マップの撮影のツール(editor::environment_capture_tool): environment_capture を持つ所ごとに 6 面をシーンのパネルのパイプラインで
// 描かせ(still_view)、読み戻した面(frame_outputs)をパノラマの .hdr にして environment_capture::file に書き、変換し終えたら
// environment_capture(と environment_light)に入れる

#include "ne/app/environment_module.h"
#include "ne/asset/meta_file.h"
#include "ne/job/job.h"
#include "ne/render/environment.h"
#include "ne/scene/components.h"
#include "ne/scene/scene.h"
#include "support/fake_rhi.h"
#include "support/offscreen_frames.h"
#include "support/test_assets.h"

#include "editor/editor_pipeline.h"
#include "editor/environment_capture_tool.h"
#include "support/wait.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <numbers>
#include <string>
#include <thread>
#include <vector>

using namespace ne;

namespace
{
    struct capture_fixture
    {
        capture_fixture()
        {
            scene::register_components( components );
            app::register_environment_components( components );
            components.types().asset_loader<render::gpu_environment>( [ this ]( const guid& id ) {
                loaded.push_back( id );
                return render::environment_asset();
            } );
        }

        ~capture_fixture() { world.registry().clear(); }

        entt::entity add_capture( std::string name, const glm::vec3& position, u32 face_size, bool with_light )
        {
            entt::registry& registry = world.registry();
            const entt::entity e = registry.create();
            registry.emplace<scene::entity_name>( e, std::move( name ) );
            registry.emplace<scene::transform>( e, scene::transform{ .position = position } );
            registry.emplace<scene::environment_capture>( e, scene::environment_capture{ .face_size = face_size, .near_plane = 0.25f } );
            if( with_light )
            {
                registry.emplace<scene::environment_light>( e );
            }
            world.update_world_transforms();
            return e;
        }

        editor::environment_capture_tool make_tool( job::scheduler* jobs = nullptr )
        {
            return editor::environment_capture_tool( { .registry = world.registry(),
                                                       .components = components,
                                                       .device = *device,
                                                       .source_root = sources.path(),
                                                       .cook = [ this ]( std::string_view source ) { cooked.emplace_back( source ); return true; },
                                                       .jobs = jobs,
                                                       .max_silent_frames = 3 } );
        }

        // 1 フレーム: results を描き終えた結果として渡し、足したビューを返す
        std::vector<app::offscreen_view> frame( editor::environment_capture_tool& tool, std::vector<render::environment_capture_face> results = {} )
        {
            app::render_result drawn;
            drawn.frame_outputs.get<render::environment_capture_results>().faces = std::move( results );
            return frames.next( [ & ]( app::frame_context& context ) { tool.update( context ); }, std::move( drawn ) );
        }

        static std::vector<render::environment_capture_face> faces( u64 request, u32 size )
        {
            std::vector<render::environment_capture_face> out;
            for( u32 face = 0; face < render::cube_face_count; ++face )
            {
                out.push_back( { .request = request,
                                 .face = face,
                                 .width = size,
                                 .height = size,
                                 .radiance = std::vector<glm::vec3>( std::size_t{ size } * size, glm::vec3( static_cast<float>( face + 1 ) ) ) } );
            }
            return out;
        }

        test::temp_folder sources;
        std::unique_ptr<rhi::device> device = test::create_fake_device();
        scene::component_registry components;
        scene::scene world;
        std::vector<std::string> cooked;
        std::vector<guid> loaded;
        test::offscreen_frames frames;
    };

    const render::environment_capture_request* request_of( const app::offscreen_view& view )
    {
        return view.parameters.find<render::environment_capture_request>();
    }

    std::string file_of( const entt::registry& registry, entt::entity e ) { return registry.get<scene::environment_capture>( e ).file; }
}

TEST_CASE_FIXTURE( capture_fixture, "撮る所ごとに 6 面を描かせ、読み戻した面を .hdr に書いて file に入れ、変換を頼み、変換し終えたら environment に入れる" )
{
    editor::environment_capture_tool tool = make_tool();
    REQUIRE( tool.available() );
    CHECK_FALSE( tool.start( sources.path() / "levels" / "first.nscene" ) );   // 撮る所が無い

    const entt::entity hall = add_capture( "Hall/1", glm::vec3( 1.0f, 2.0f, 3.0f ), 16, true );
    CHECK_FALSE( tool.start( std::filesystem::temp_directory_path() / "elsewhere.nscene" ) );   // 元のアセットのフォルダの外
    const auto started = tool.start( sources.path() / "levels" / "first.nscene" );
    REQUIRE( started );
    CHECK( started.value() == 1 );
    CHECK( tool.capturing() );

    // 1 フレーム目: 6 面(シーンのパネルのパイプライン、縦の画角 90°、面ごとのビュー)
    const std::vector<app::offscreen_view> views = frame( tool );
    REQUIRE( views.size() == render::cube_face_count );
    u64 request = 0;
    for( u32 face = 0; face < render::cube_face_count; ++face )
    {
        CAPTURE( face );
        const app::offscreen_view& v = views[ face ];
        CHECK( v.pipeline == editor::view_pipelines::scene );
        REQUIRE( request_of( v ) );
        CHECK( request_of( v )->face == face );
        request = request_of( v )->request;
        CHECK( v.view == render::cube_face_view( face, glm::vec3( 1.0f, 2.0f, 3.0f ) ) );
        CHECK( v.lens.vertical_fov == doctest::Approx( std::numbers::pi_v<float> * 0.5f ) );
        CHECK( v.lens.near_plane == 0.25f );
        CHECK( v.view_key == editor::environment_capture_tool::view_key( face ) );
        CHECK( v.parameters.find<render::still_view>() );   // 揺らさず、前の撮影の履歴も使わない
        CHECK( v.target.width == 16 );
    }
    CHECK( request != 0 );

    // 読み戻しを待つ間は何も足さない(フレームを回すのはパイプラインの waiting())
    CHECK( frame( tool ).empty() );

    // 別の頼みの面は使わない。届いた面は 1 度ずつ(後から同じ面が来ても前のまま)
    std::vector<render::environment_capture_face> some = faces( request + 100, 16 );
    std::vector<render::environment_capture_face> mine = faces( request, 16 );
    some.insert( some.end(), mine.begin(), mine.begin() + 3 );
    CHECK( frame( tool, std::move( some ) ).empty() );
    CHECK( tool.capturing() );
    CHECK( frame( tool, std::vector<render::environment_capture_face>( mine.begin(), mine.begin() + 3 ) ).empty() );
    CHECK( tool.capturing() );

    // 6 面そろった(描いた大きさが面の大きさと違っても使う): シーンの隣の <シーン>_<名前>.hdr を書いて file に入れる
    CHECK( frame( tool, faces( request, 24 ) ).empty() );
    CHECK_FALSE( tool.capturing() );
    const std::filesystem::path file = sources.path() / "levels" / "first_Hall_1.hdr";
    REQUIRE( std::filesystem::exists( file ) );
    CHECK( cooked == std::vector<std::string>{ "levels/first_Hall_1.hdr" } );
    CHECK( file_of( world.registry(), hall ) == "levels/first_Hall_1.hdr" );
    const auto meta = asset::meta_file::load( asset::meta_path_for( file ) );
    REQUIRE( meta );

    // 変換し終えたら environment_capture と environment_light に入れる
    tool.assets_cooked( std::vector<asset::asset_entry>{ { .id = guid{ 5, 5 } } } );
    CHECK( loaded.empty() );
    tool.assets_cooked( std::vector<asset::asset_entry>{ { .id = meta->id() } } );
    CHECK( loaded == std::vector<guid>{ meta->id(), meta->id() } );
    CHECK( world.registry().all_of<scene::environment_capture>( hall ) );

    // 撮り直すと file に上書きする(名前を変えても・別のシーンからでも同じファイル、同じ GUID)
    world.registry().get<scene::entity_name>( hall ).value = "Lobby";
    REQUIRE( tool.start( sources.path() / "other.nscene" ) );
    const std::vector<app::offscreen_view> again = frame( tool );
    REQUIRE( again.size() == render::cube_face_count );
    frame( tool, faces( request_of( again[ 0 ] )->request, 16 ) );
    CHECK_FALSE( tool.capturing() );
    CHECK( cooked.back() == "levels/first_Hall_1.hdr" );
    CHECK( file_of( world.registry(), hall ) == "levels/first_Hall_1.hdr" );
    CHECK_FALSE( std::filesystem::exists( sources.path() / "other_Lobby.hdr" ) );
    CHECK( asset::meta_file::load( asset::meta_path_for( file ) )->id() == meta->id() );
}

TEST_CASE_FIXTURE( capture_fixture, "撮る所を順に撮る。同じ名前・すでにあるファイルは名前に番号を足す。結果が届かなければ諦める" )
{
    sources.write( "a_Room.hdr", {} );   // 別のもの
    add_capture( "Room", glm::vec3( 0.0f ), 16, false );
    add_capture( "Room", glm::vec3( 5.0f ), 32, false );
    editor::environment_capture_tool tool = make_tool();
    REQUIRE( tool.start( sources.path() / "a.nscene" ).value() == 2 );

    std::vector<u32> sizes;
    for( int shot = 0; shot < 2; ++shot )
    {
        const std::vector<app::offscreen_view> views = frame( tool );
        REQUIRE( views.size() == 6 );
        sizes.push_back( views[ 0 ].target.width );   // 面の大きさは撮る所ごと
        CHECK( frame( tool, faces( request_of( views[ 0 ] )->request, views[ 0 ].target.width ) ).empty() );
    }
    std::ranges::sort( sizes );
    CHECK( sizes == std::vector<u32>{ 16, 32 } );
    CHECK_FALSE( tool.capturing() );
    CHECK( std::filesystem::file_size( sources.path() / "a_Room.hdr" ) == 0 );   // 上書きしない
    CHECK( std::filesystem::exists( sources.path() / "a_Room_2.hdr" ) );
    CHECK( std::filesystem::exists( sources.path() / "a_Room_3.hdr" ) );

    REQUIRE( tool.start( sources.path() / "a.nscene" ) );
    for( int i = 0; i < 6 && tool.capturing(); ++i )
    {
        frame( tool );
    }
    CHECK_FALSE( tool.capturing() );   // max_silent_frames(3)を超えた
}

TEST_CASE_FIXTURE( capture_fixture, "ジョブがあれば .hdr の中身はジョブで作る(できるまで次の撮る所へ進まない)。途中でやめると待つ" )
{
    std::unique_ptr<job::scheduler> jobs = job::scheduler::create( { .worker_threads = 1 } ).value();
    const entt::entity a = add_capture( "A", glm::vec3( 0.0f ), 16, false );
    const entt::entity b = add_capture( "B", glm::vec3( 1.0f ), 16, false );
    {
        editor::environment_capture_tool tool = make_tool( jobs.get() );
        REQUIRE( tool.start( sources.path() / "j.nscene" ).value() == 2 );
        const std::vector<app::offscreen_view> first = frame( tool );
        REQUIRE( first.size() == 6 );
        CHECK( frame( tool, faces( request_of( first[ 0 ] )->request, 16 ) ).empty() );

        // 書き終えたフレームで次の撮る所のビューを足す
        std::vector<app::offscreen_view> second;
        test::pump_until( [ & ] { return !second.empty(); }, [ & ] {
            second = frame( tool );
            std::this_thread::yield();
        } );
        REQUIRE( second.size() == 6 );
        CHECK( cooked.size() == 1 );
        frame( tool, faces( request_of( second[ 0 ] )->request, 16 ) );
        test::pump_until( [ & ] { return !tool.capturing(); }, [ & ] {
            frame( tool );
            std::this_thread::yield();
        } );
        CHECK_FALSE( tool.capturing() );
        CHECK( cooked.size() == 2 );
        CHECK( file_of( world.registry(), a ) != file_of( world.registry(), b ) );

        // 作っている途中で壊しても待つ
        REQUIRE( tool.start( sources.path() / "j.nscene" ) );
        const std::vector<app::offscreen_view> views = frame( tool );
        frame( tool, faces( request_of( views[ 0 ] )->request, 16 ) );
    }
}
