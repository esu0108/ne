// ナビゲーションのツール(editor::nav_tool): NavMesh を焼いてシーンの隣に書き、変換し終えたらシーンの baked に入れる。表示と経路を試す

#include "ne/asset/meta_file.h"
#include "ne/core/math.h"
#include "ne/job/job.h"
#include "ne/nav/components.h"
#include "ne/nav/crowd.h"
#include "ne/physics/components.h"
#include "ne/scene/components.h"
#include "ne/scene/debug_draw.h"
#include "support/pointer_input.h"
#include "support/test_assets.h"

#include "editor/nav_tool.h"

#include <doctest/doctest.h>

#include <glm/gtc/matrix_transform.hpp>

#include <string>
#include <vector>

using namespace ne;

namespace
{
    struct nav_fixture
    {
        nav_fixture()
        {
            scene::register_components( components );
            nav::register_components( components );
            components.types().asset_loader<nav::nav_mesh>( [ this ]( const guid& id ) {
                loaded.push_back( id );
                return asset::asset<nav::nav_mesh>();
            } );
            const entt::entity floor = registry.create();
            registry.emplace<scene::transform>( floor, scene::transform{ .position = glm::vec3( 0.0f, -0.5f, 0.0f ) } );
            registry.emplace<physics::collider>( floor, physics::collider{ .shape = physics::box_shape{ glm::vec3( 10.0f, 0.5f, 10.0f ) } } );
        }

        editor::nav_tool make_tool()
        {
            return editor::nav_tool( { .registry = registry,
                                       .components = components,
                                       .jobs = *jobs,
                                       .source_root = folder.path(),
                                       .cook = [ this ]( std::string_view source ) { cooked.emplace_back( source ); } } );
        }

        // 真上 20 m から見下ろす(画面の中心が原点)
        static ui::world_camera camera()
        {
            const glm::mat4 view = glm::lookAt( glm::vec3( 0.0f, 20.0f, 0.001f ), glm::vec3( 0.0f ), glm::vec3( 0.0f, 0.0f, -1.0f ) );
            const glm::mat4 projection = math::perspective_reversed_z( glm::radians( 60.0f ), 1.0f, 0.1f );
            return ui::world_camera::from( view, projection, glm::vec2( 600.0f ) );
        }

        static platform::input_state click( glm::vec2 p )
        {
            platform::input_state s = test::press_at( p );
            s.buttons_pressed.set( static_cast<u8>( platform::mouse_button::left ) );
            return s;
        }

        scene::component_registry components;
        entt::registry registry;
        std::unique_ptr<job::scheduler> jobs = job::scheduler::create( { .worker_threads = 2 } ).value();
        test::temp_folder folder;
        std::vector<std::string> cooked;
        std::vector<guid> loaded;
    };
}

TEST_CASE_FIXTURE( nav_fixture, "焼くとシーンの隣に .nnav とメタファイルを書き、変換を頼み、変換し終えたら baked に入れる" )
{
    editor::nav_tool tool = make_tool();
    REQUIRE( tool.available() );
    const auto baked = tool.bake( folder.path() / "levels" / "first.nscene" );
    REQUIRE( baked );
    CHECK( baked->file == folder.path() / "levels" / "first.nnav" );
    CHECK( baked->stats.polygons > 0 );
    CHECK( std::filesystem::exists( baked->file ) );
    REQUIRE( cooked == std::vector<std::string>{ "levels/first.nnav" } );
    const auto meta = asset::meta_file::load( asset::meta_path_for( baked->file ) );
    REQUIRE( meta );
    CHECK( meta->type() == "navmesh" );

    // nav_mesh_settings が無かったので「NavMesh」を作った
    const auto holders = registry.view<nav::nav_mesh_settings>();
    REQUIRE( holders.size() == 1 );
    CHECK( registry.get<scene::entity_name>( holders.front() ).value == "NavMesh" );

    // ほかのアセットの変換では何もしない。焼いたものが終われば baked を読む
    tool.assets_cooked( std::vector<asset::asset_entry>{ { .id = guid{ 0, 1 }, .type = "mesh" } } );
    CHECK( loaded.empty() );
    tool.assets_cooked( std::vector<asset::asset_entry>{ { .id = meta->id(), .type = "navmesh" } } );
    CHECK( loaded == std::vector<guid>{ meta->id() } );

    // 焼き直しても同じ GUID・同じエンティティ
    REQUIRE( tool.bake( folder.path() / "levels" / "first.nscene" ) );
    CHECK( asset::meta_file::load( asset::meta_path_for( baked->file ) )->id() == meta->id() );
    CHECK( registry.view<nav::nav_mesh_settings>().size() == 1 );
}

TEST_CASE_FIXTURE( nav_fixture, "焼けないとき: nav のコンポーネントが無い、シーンが元のアセットのフォルダの外、静的なコライダーが無い" )
{
    scene::component_registry bare;
    scene::register_components( bare );
    editor::nav_tool without( { .registry = registry, .components = bare, .jobs = *jobs, .source_root = folder.path() } );
    CHECK_FALSE( without.available() );
    CHECK_FALSE( without.bake( folder.path() / "level.nscene" ) );

    editor::nav_tool tool = make_tool();
    CHECK_FALSE( tool.bake( {} ) );
    CHECK_FALSE( tool.bake( folder.path().parent_path() / "elsewhere.nscene" ) );
    registry.clear();
    CHECK_FALSE( tool.bake( folder.path() / "level.nscene" ) );
    CHECK( cooked.empty() );
}

TEST_CASE_FIXTURE( nav_fixture, "経路を試す: 2 回クリックで始点と終点、その間の経路。試していなければクリックを使わない" )
{
    editor::nav_tool tool = make_tool();
    REQUIRE( tool.bake( folder.path() / "level.nscene" ) );
    const ui::world_camera view = camera();

    CHECK_FALSE( tool.update( click( { 300.0f, 300.0f } ), view, true ) );   // 試していない(選ぶに渡す)
    tool.set_testing_path( true );
    CHECK_FALSE( tool.update( click( { 300.0f, 300.0f } ), view, false ) );   // ポインタが外
    CHECK( tool.update( click( { 300.0f, 300.0f } ), view, true ) );
    CHECK_FALSE( tool.path().found() );
    CHECK( tool.update( click( { 450.0f, 200.0f } ), view, true ) );
    REQUIRE( tool.path().found() );
    CHECK( tool.path().complete );
    CHECK( glm::length( tool.path().points.front() ) < 0.3f );
    CHECK( tool.path().points.back().x > 2.0f );
    CHECK( tool.path().points.back().z < -2.0f );

    tool.set_shown( true );
    scene::debug_draw lines;
    tool.draw( lines );
    CHECK_FALSE( lines.take( 0.0f ).empty() );

    CHECK( tool.update( click( { 300.0f, 300.0f } ), view, true ) );   // 3 回目: 始点からやり直す
    CHECK_FALSE( tool.path().found() );
    tool.set_testing_path( false );
    CHECK_FALSE( tool.path().found() );
}

TEST_CASE_FIXTURE( nav_fixture, "経路を試す: 選んでいるものが nav_agent なら、クリックした所をその目的地にする。エージェントを描く" )
{
    editor::selection selected;
    editor::nav_tool tool( { .registry = registry, .components = components, .jobs = *jobs, .source_root = folder.path(), .selected = &selected } );
    REQUIRE( tool.bake( folder.path() / "level.nscene" ) );
    const entt::entity agent = registry.create();
    registry.emplace<scene::transform>( agent );
    registry.emplace<nav::nav_agent>( agent );
    selected.select( agent );
    tool.set_testing_path( true );
    CHECK( tool.update( click( { 450.0f, 300.0f } ), camera(), true ) );
    REQUIRE( nav::status_of( registry, agent ) == nav::agent_status::waiting );
    CHECK( registry.get<nav::nav_agent_state>( agent ).destination.x > 2.0f );
    CHECK_FALSE( tool.path().found() );   // 2 点の経路は試さない

    scene::debug_draw lines;
    tool.draw( lines );
    const std::size_t without = lines.take( 0.0f ).overlay.size();
    tool.set_agents_shown( true );
    tool.draw( lines );
    CHECK( lines.take( 0.0f ).overlay.size() > without );
}
