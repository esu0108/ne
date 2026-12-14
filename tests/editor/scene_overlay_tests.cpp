// シーンのパネルに重ねるマーク(engine/src/editor/scene_overlay.h): 光とカメラのアイコン、太陽の光線

#include "editor/editor_shell.h"
#include "editor/scene_overlay.h"
#include "ne/core/math.h"
#include "ne/editor/editor_texts.h"
#include "ne/render/light_probes.h"
#include "ne/scene/camera.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"
#include "ne/ui/draw_list.h"
#include "ne/ui/icons.h"

#include <doctest/doctest.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <memory>

using namespace ne;

namespace
{
    // 光の進む向きが direction になる回転(-Z を向ける)
    glm::quat facing( glm::vec3 direction )
    {
        const glm::vec3 d = glm::normalize( direction );
        const glm::vec3 up = std::abs( d.y ) > 0.99f ? glm::vec3( 1, 0, 0 ) : glm::vec3( 0, 1, 0 );
        return glm::quatLookAtRH( d, up );
    }

    struct overlay_fixture
    {
        overlay_fixture()
        {
            editor::add_editor_texts( texts );
            texts.set_language( "ja" );
            shell = std::make_unique<editor::editor_shell>( text, texts, std::filesystem::path() );
            overlay = std::make_unique<editor::scene_overlay>( shell->doc(), shell->panel_content( editor::panels::scene ) );
            camera = ui::world_camera::from( glm::lookAt( glm::vec3( 0, 2, 10 ), glm::vec3( 0, 0, 0 ), glm::vec3( 0, 1, 0 ) ),
                                             math::perspective_reversed_z( glm::radians( 50.0f ), 800.0f / 600.0f, 0.1f ), glm::vec2( 800, 600 ) );
        }
        ~overlay_fixture()
        {
            overlay.reset();
            shell.reset();
        }

        entt::entity sun( glm::vec3 position, glm::vec3 direction )
        {
            const entt::entity e = registry.create();
            registry.emplace<scene::transform>( e, scene::transform{ .position = position, .rotation = facing( direction ) } );
            registry.emplace<scene::directional_light>( e );
            return e;
        }

        void frame()
        {
            overlay->update( registry, selected, camera );
            shell->begin_frame( {}, 0.016f );
            shell->end_frame( glm::vec2( 1200, 800 ), 1.0f, {} );
        }

        ui::text_system text;
        editor::text_catalog texts;
        entt::registry registry;
        entt::entity selected = entt::null;
        ui::world_camera camera;
        std::unique_ptr<editor::editor_shell> shell;
        std::unique_ptr<editor::scene_overlay> overlay;
    };
}

TEST_CASE( "icons: sun・bulb・spot・camera・flame がある" )
{
    for( const std::string_view name : { "sun", "bulb", "spot", "camera", "flame" } )
    {
        REQUIRE_MESSAGE( ui::find_icon( name ), name );
        CHECK_FALSE( ui::find_icon( name )->segments.empty() );
    }
}

TEST_CASE_FIXTURE( overlay_fixture, "scene_overlay: 光とカメラのアイコンを遠いものから並べ、カメラの後ろと画面の外は出さない" )
{
    const entt::entity near_light = registry.create();
    registry.emplace<scene::transform>( near_light, scene::transform{ .position = glm::vec3( 0, 0, 5 ) } );
    registry.emplace<scene::point_light>( near_light, scene::point_light{ .color = glm::vec3( 0.5f, 0.0f, 0.0f ) } );
    const entt::entity sun_entity = sun( glm::vec3( 0, 0, -5 ), glm::vec3( 0, -1, 0 ) );
    const entt::entity behind = registry.create();
    registry.emplace<scene::transform>( behind, scene::transform{ .position = glm::vec3( 0, 0, 20 ) } );
    registry.emplace<scene::camera>( behind );
    const entt::entity outside = registry.create();
    registry.emplace<scene::transform>( outside, scene::transform{ .position = glm::vec3( 100, 0, 0 ) } );
    registry.emplace<scene::spot_light>( outside );
    selected = sun_entity;
    frame();

    const auto icons = overlay->icons();
    REQUIRE( icons.size() == 2 );
    CHECK( ( icons[ 0 ].entity == sun_entity ) );   // 遠い
    CHECK( icons[ 0 ].kind == editor::scene_icon_kind::sun );
    CHECK( icons[ 0 ].selected );
    CHECK( ( icons[ 1 ].entity == near_light ) );
    CHECK( icons[ 1 ].kind == editor::scene_icon_kind::bulb );
    CHECK( icons[ 1 ].color.r == 255 );   // 暗い赤でも一番明るい成分を 1 に
    CHECK( icons[ 1 ].color.g == 0 );
    CHECK( icons[ 1 ].position.x == doctest::Approx( 400.0f ).epsilon( 0.01 ) );   // 画面の真ん中の列

    ui::draw_list list;   // 描ける(アイコンの canvas)
    shell->paint( list );
    CHECK( list.primitives().size() > 10 );
}

TEST_CASE_FIXTURE( overlay_fixture, "scene_overlay: 光線は選んでいる平行光源だけに 1 本。地面まで線を伸ばす" )
{
    const entt::entity e = sun( glm::vec3( 0, 4, 0 ), glm::vec3( 0, -1, 1 ) );
    scene::debug_draw debug;
    overlay->draw( registry, entt::null, camera, debug );
    CHECK( debug.take( 0.016f ).empty() );   // 選んでいなければ描かない

    overlay->draw( registry, e, camera, debug );
    const scene::debug_lines lines = debug.take( 0.016f );
    CHECK( lines.depth_tested.empty() );   // 物の陰でも見える
    CHECK( lines.overlay.size() > 0 );
    // 光の位置から出る線は、矢印の軸と地面への線の 2 本だけ。地面に当たる所(4 m 下がる間に 4 m 進む)を通る
    int from_origin = 0;
    bool hits_ground = false;
    for( const scene::debug_vertex& v : lines.overlay )
    {
        from_origin += glm::distance( v.position, glm::vec3( 0, 4, 0 ) ) < 1e-4f ? 1 : 0;
        hits_ground = hits_ground || glm::distance( v.position, glm::vec3( 0, 0, 4 ) ) < 1e-3f;
    }
    CHECK( from_origin == 2 );
    CHECK( hits_ground );
}

TEST_CASE_FIXTURE( overlay_fixture, "scene_overlay: 選んでいるカメラの視錐台。遠い面は表示の距離、縦横比はゲームのパネル。ピントの面は f_stop > 0 のときだけ" )
{
    // (0, 1, 5) から -Z を向くカメラ。画角 60°
    const entt::entity cam = registry.create();
    registry.emplace<scene::transform>( cam, scene::transform{ .position = glm::vec3( 0, 1, 5 ) } );
    registry.emplace<scene::camera>( cam, scene::camera{ .vertical_fov = glm::radians( 60.0f ), .near_plane = 0.5f } );
    const entt::entity light = sun( glm::vec3( 0, 4, 0 ), glm::vec3( 0, -1, 0 ) );
    scene::debug_draw debug;

    const entt::entity none[] = { light };   // カメラでないものだけ: 描かない
    overlay->draw_frustums( registry, none, 2.0f, debug );
    CHECK( debug.take( 0.016f ).empty() );

    const entt::entity chosen[] = { light, cam };
    overlay->draw_frustums( registry, chosen, 2.0f, debug );
    const scene::debug_lines lines = debug.take( 0.016f );
    CHECK( lines.depth_tested.empty() );                  // 物の陰でも見える
    CHECK( lines.overlay.size() == ( 12 + 3 ) * 2 );      // 視錐台の 12 本と上向きの三角の 3 本
    // 遠い面の右上の角: 5 m 先、高さ tan(30°) × 5、幅はその 2 倍(縦横比 2)
    const float h = std::tan( glm::radians( 30.0f ) ) * 5.0f;
    const glm::vec3 corner = glm::vec3( 0, 1, 5 ) + glm::vec3( h * 2.0f, h, -5.0f );
    const glm::vec3 near_corner = glm::vec3( 0, 1, 5 ) + glm::vec3( 0.5f * h / 5.0f * 2.0f, 0.5f * h / 5.0f, -0.5f );
    bool far_found = false;
    bool near_found = false;
    for( const scene::debug_vertex& v : lines.overlay )
    {
        far_found = far_found || glm::distance( v.position, corner ) < 1e-3f;
        near_found = near_found || glm::distance( v.position, near_corner ) < 1e-3f;
    }
    CHECK( far_found );
    CHECK( near_found );

    // 被写界深度を使うとピントの面(4 本)も
    registry.get<scene::camera>( cam ).f_stop = 2.8f;
    registry.get<scene::camera>( cam ).focus_distance = 3.0f;
    overlay->draw_frustums( registry, chosen, 2.0f, debug );
    CHECK( debug.take( 0.016f ).overlay.size() == ( 12 + 3 + 4 ) * 2 );
}

TEST_CASE_FIXTURE( overlay_fixture, "scene_overlay: 選んでいるライトプローブのボリュームの範囲(枠の 12 本)。位置・回転・大きさはボリュームのもの。無効のボリュームは灰色" )
{
    const entt::entity box = registry.create();
    registry.emplace<scene::transform>( box, scene::transform{ .position = glm::vec3( 1, 2, 3 ) } );
    registry.emplace<scene::light_probe_volume>( box, scene::light_probe_volume{ .size = glm::vec3( 4, 2, 6 ) } );
    const entt::entity light = sun( glm::vec3( 0, 4, 0 ), glm::vec3( 0, -1, 0 ) );
    scene::debug_draw debug;

    const entt::entity none[] = { light };
    overlay->draw_light_probes( registry, none, debug );
    CHECK( debug.take( 0.016f ).empty() );

    const entt::entity chosen[] = { light, box };
    overlay->draw_light_probes( registry, chosen, debug );
    const scene::debug_lines lines = debug.take( 0.016f );
    CHECK( lines.depth_tested.empty() );   // 物の陰でも見える
    REQUIRE( lines.overlay.size() == 12 * 2 );
    const glm::vec3 half = render::light_probe_box_size( glm::vec3( 4, 2, 6 ) ) * 0.5f;
    bool corner = false;
    for( const scene::debug_vertex& v : lines.overlay )
    {
        corner = corner || glm::distance( v.position, glm::vec3( 1, 2, 3 ) + half ) < 1e-3f;
    }
    CHECK( corner );
    const u32 enabled_color = lines.overlay.front().color;

    registry.get<scene::light_probe_volume>( box ).enabled = false;
    overlay->draw_light_probes( registry, chosen, debug );
    const scene::debug_lines off = debug.take( 0.016f );
    REQUIRE( off.overlay.size() == 12 * 2 );
    CHECK( off.overlay.front().color != enabled_color );
}

TEST_CASE_FIXTURE( overlay_fixture, "scene_overlay: 選んでいるエミッターの出す形(ワールド行列で拡大・縮小も)。cone・box は出す向きの矢印。アイコンは炎" )
{
    const entt::entity e = registry.create();
    registry.emplace<scene::transform>( e, scene::transform{ .position = glm::vec3( 1, 0, 0 ), .scale = glm::vec3( 2.0f ) } );
    registry.emplace<scene::particle_emitter>( e, scene::particle_emitter{ .radius = 0.5f } );
    const entt::entity light = sun( glm::vec3( 0, 4, 0 ), glm::vec3( 0, -1, 0 ) );
    scene::debug_draw debug;

    const entt::entity none[] = { light };
    overlay->draw_particle_emitters( registry, none, debug );
    CHECK( debug.take( 0.016f ).empty() );

    const entt::entity chosen[] = { light, e };
    const auto segments = [ & ]( scene::particle_shape shape ) {
        registry.get<scene::particle_emitter>( e ).shape = shape;
        overlay->draw_particle_emitters( registry, chosen, debug );
        const scene::debug_lines lines = debug.take( 0.016f );
        CHECK( lines.depth_tested.empty() );   // 物の陰でも見える
        return lines.overlay.size() / 2;
    };
    CHECK( segments( scene::particle_shape::point ) == 3 );
    CHECK( segments( scene::particle_shape::sphere ) == 3 * 32 );
    CHECK( segments( scene::particle_shape::cone ) == 2 * 32 + 4 + 5 );   // 2 つの円、つなぐ線、矢印
    CHECK( segments( scene::particle_shape::box ) == 12 + 5 );

    // 拡大・縮小: 半径 0.5 × 2 の球
    registry.get<scene::particle_emitter>( e ).shape = scene::particle_shape::sphere;
    overlay->draw_particle_emitters( registry, chosen, debug );
    float farthest = 0.0f;
    for( const scene::debug_vertex& v : debug.take( 0.016f ).overlay )
    {
        farthest = std::max( farthest, glm::distance( v.position, glm::vec3( 1, 0, 0 ) ) );
    }
    CHECK( farthest == doctest::Approx( 1.0f ).epsilon( 1e-3 ) );

    frame();
    bool flame = false;
    for( const editor::scene_icon& icon : overlay->icons() )
    {
        flame = flame || ( icon.entity == e && icon.kind == editor::scene_icon_kind::particles );
    }
    CHECK( flame );
}
