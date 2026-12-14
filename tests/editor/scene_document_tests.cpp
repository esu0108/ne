// エディタのシーンのファイル(engine/src/editor/scene_document.h): 保存・開く・変わったかを見る

#include "editor/scene_document.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"
#include "support/read_file.h"
#include "support/temp_folder.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>

using namespace ne;

namespace
{
    struct document_fixture
    {
        document_fixture()
        {
            scene::register_components( components );
            box = registry.create();
            registry.emplace<scene::entity_name>( box, "箱" );
            registry.emplace<scene::transform>( box );
        }

        std::string read() const { return test::read_text( file ); }
        void move_box( float x )
        {
            registry.patch<scene::transform>( box, [ x ]( scene::transform& t ) { t.position.x = x; } );
        }

        const test::temp_folder folder{ "scene_document" };
        const std::filesystem::path file = folder / "scenes" / "main.nscene";
        scene::component_registry components;
        entt::registry registry;
        entt::entity box = entt::null;
    };
}

TEST_CASE_FIXTURE( document_fixture, "scene_document: フォルダを作って保存し(一時ファイルは残さない)、開くとシーンを作り直す" )
{
    editor::scene_document document( registry, components, file );
    CHECK( document.can_save() );
    CHECK_FALSE( document.exists() );
    REQUIRE( document.save() );
    CHECK( document.exists() );
    CHECK_FALSE( std::filesystem::exists( folder / "scenes" / "main.nscene.saving" ) );
    CHECK( read().find( "\"箱\"" ) != std::string::npos );

    move_box( 5.0f );
    REQUIRE( document.save() );   // 置き換える
    registry.destroy( box );
    const entt::entity extra = registry.create();
    registry.emplace<scene::entity_name>( extra, "後から" );

    REQUIRE( document.open() );
    CHECK_FALSE( registry.valid( extra ) );
    const entt::entity restored = scene::find_by_name( registry, "箱" );
    REQUIRE( ( restored != entt::null ) );
    CHECK( registry.get<scene::transform>( restored ).position.x == doctest::Approx( 5.0f ) );
    CHECK_FALSE( document.modified() );
}

TEST_CASE_FIXTURE( document_fixture, "scene_document: 変わったかは、少し待ってから保存した中身と比べる(同じ値に戻せば変わっていない)" )
{
    editor::scene_document document( registry, components, file );
    document.mark_saved();
    document.update( 1.0f );
    CHECK_FALSE( document.modified() );

    move_box( 2.0f );
    document.update( 0.01f );   // 前に比べてから時間が経っているので、すぐ比べる
    CHECK( document.modified() );
    move_box( 0.0f );
    document.update( 0.01f );
    CHECK( document.modified() );   // まだ比べない(間隔の中)
    document.update( editor::scene_document::check_interval );
    CHECK_FALSE( document.modified() );

    // プレイしている間は比べず、戻ったら比べ直す
    move_box( 3.0f );
    document.update( 1.0f, false );
    CHECK_FALSE( document.modified() );
    document.update( 0.0f, true );
    CHECK( document.modified() );
    REQUIRE( document.save() );
    CHECK_FALSE( document.modified() );
}

TEST_CASE_FIXTURE( document_fixture, "scene_document: 保存先が無ければ保存できない。読めないファイルはエラー" )
{
    editor::scene_document nowhere( registry, components, {} );
    CHECK_FALSE( nowhere.can_save() );
    CHECK_FALSE( nowhere.exists() );
    CHECK_FALSE( nowhere.save() );

    std::filesystem::create_directories( file.parent_path() );
    std::ofstream( file ) << "{ broken";
    editor::scene_document broken( registry, components, file );
    CHECK( broken.exists() );
    CHECK_FALSE( broken.open() );
}
