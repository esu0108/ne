// 必要なときだけ描く: 描画リストの中身のハッシュ(ne/ui/draw_list.h)と、シーンのパネルが描き直すマーク(engine/src/editor/scene_viewport.h)

#include "editor/editor_shell.h"
#include "editor/scene_viewport.h"
#include "ne/app/input_focus.h"
#include "ne/editor/editor_texts.h"
#include "ne/scene/components.h"
#include "ne/ui/draw_list.h"
#include "support/fake_rhi.h"
#include "support/pointer_input.h"

#include <doctest/doctest.h>

#include <memory>

using namespace ne;
using namespace ne::test;

TEST_CASE( "draw_list::content_hash: 同じ描き方なら同じ、色や位置が違えば違う" )
{
    const auto draw = []( ui::color fill, float x ) {
        ui::draw_list list;
        list.add_box( ui::rect::from_size( glm::vec2( x, 10.0f ), glm::vec2( 40.0f, 20.0f ) ), { .fill = fill } );
        return list.content_hash();
    };
    CHECK( ui::draw_list().content_hash() == ui::draw_list().content_hash() );
    CHECK( draw( ui::color::rgb( 0x4C8DFF ), 5.0f ) == draw( ui::color::rgb( 0x4C8DFF ), 5.0f ) );
    CHECK( draw( ui::color::rgb( 0x4C8DFF ), 5.0f ) != draw( ui::color::rgb( 0xEF6B73 ), 5.0f ) );
    CHECK( draw( ui::color::rgb( 0x4C8DFF ), 5.0f ) != draw( ui::color::rgb( 0x4C8DFF ), 6.0f ) );
    CHECK( draw( ui::color::rgb( 0x4C8DFF ), 5.0f ) != ui::draw_list().content_hash() );
}

namespace
{
    struct viewport_fixture
    {
        viewport_fixture()
        {
            editor::add_editor_texts( texts );
            scene::register_components( components );
            shell = std::make_unique<editor::editor_shell>( text, texts, std::filesystem::path() );
            viewport = std::make_unique<editor::scene_viewport>( editor::scene_viewport_desc{ .device = *device,
                                                                                               .registry = registry,
                                                                                               .components = components,
                                                                                               .doc = shell->doc(),
                                                                                               .content = shell->panel_content( editor::panels::scene ) } );
        }
        ~viewport_fixture()
        {
            viewport.reset();
            shell.reset();
        }

        // 1 フレーム回して、シーンのビューを描き直すか
        bool frame( const platform::input_state& input = at( glm::vec2( -10.0f ) ) )
        {
            app::frame_packet packet;
            app::input_focus focus;
            app::frame_context context{ .number = number++, .input = input, .focus = focus, .packet = packet };
            viewport->update( context, { .area = ui::rect{ glm::vec2( 0.0f ), glm::vec2( 320.0f, 200.0f ) }, .viewport = glm::vec2( 800.0f, 600.0f ) }, selected );
            viewport->finish( context, selected );
            REQUIRE( packet.offscreen_views.size() == 1 );
            CHECK( packet.offscreen_views[ 0 ].changed == viewport->view_changed() );
            return packet.offscreen_views[ 0 ].changed;
        }

        std::unique_ptr<rhi::device> device = test::create_fake_device();
        ui::text_system text;
        editor::text_catalog texts;
        scene::component_registry components;
        entt::registry registry;
        editor::selection selected;
        std::unique_ptr<editor::editor_shell> shell;
        std::unique_ptr<editor::scene_viewport> viewport;
        u64 number = 0;
    };
}

TEST_CASE_FIXTURE( viewport_fixture, "scene_viewport: 描き直すのは、カメラ・パネルの大きさ・輪郭線・コンポーネントが変わったときだけ" )
{
    CHECK( frame() );   // 初め
    CHECK_FALSE( frame() );
    CHECK_FALSE( frame( at( glm::vec2( 100.0f, 100.0f ) ) ) );   // カーソルを動かしただけ

    viewport->view().camera.set_position( glm::vec3( 1.0f, 2.0f, 3.0f ) );
    CHECK( frame() );
    CHECK_FALSE( frame() );

    const entt::entity e = registry.create();
    registry.emplace<scene::transform>( e );   // 登録したコンポーネントを足した
    CHECK( frame() );
    CHECK( viewport->scene_changed() );
    CHECK_FALSE( frame() );
    CHECK_FALSE( viewport->scene_changed() );
    registry.patch<scene::transform>( e, []( scene::transform& t ) { t.position.x = 4.0f; } );
    CHECK( frame() );

    registry.emplace<scene::mesh_renderer>( e );
    frame();
    selected.select( e );   // 輪郭線の対象が変わる
    CHECK( frame() );
    CHECK_FALSE( frame() );
}
