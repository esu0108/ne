// シーンのパネルの矩形選択(engine/src/editor/marquee_select.h): 当て方(メッシュの境界の箱の中心・形の無いものの位置・カメラの
// 後ろ・プレハブのルート)と、ドラッグ(始まる距離・選び直す・Shift で足す・Ctrl で外す・Esc で戻す・Alt と右ボタンでは始めない)

#include "editor/marquee_select.h"
#include "ne/render/gpu_mesh.h"
#include "ne/scene/components.h"
#include "ne/scene/prefab.h"
#include "support/pointer_input.h"
#include "support/prefab_library.h"

#include <doctest/doctest.h>

#include <glm/gtc/matrix_transform.hpp>

#include <vector>

using namespace ne;
using namespace ne::test;

namespace
{
    constexpr glm::vec2 viewport( 800.0f, 600.0f );

    // 読み終わったメッシュ(境界の箱だけ)を作るストレージ
    class test_meshes final : public asset::asset_storage<render::gpu_mesh>
    {
    public:
        asset::asset<render::gpu_mesh> add( glm::vec3 lo, glm::vec3 hi )
        {
            const u32 index = allocate_slot( guid{ 77, ++m_next } );
            render::gpu_mesh mesh;
            for( int i = 0; i < 3; ++i )
            {
                mesh.bounds.aabb_min[ i ] = lo[ i ];
                mesh.bounds.aabb_max[ i ] = hi[ i ];
            }
            set_value( index, std::move( mesh ) );
            return make_reference( index );
        }

    private:
        u64 m_next = 0;
    };

    platform::input_state with_keys( platform::input_state s, std::initializer_list<platform::key> held )
    {
        for( const platform::key k : held )
        {
            s.keys_down.set( static_cast<u8>( k ) );
        }
        return s;
    }

    struct marquee_fixture
    {
        marquee_fixture()
        {
            scene::register_components( components );
            // 原点から +Z に 10 m 離れて -Z を見る(画面の中心が原点)
            camera = ui::world_camera::from( glm::lookAt( glm::vec3( 0.0f, 0.0f, 10.0f ), glm::vec3( 0.0f ), glm::vec3( 0.0f, 1.0f, 0.0f ) ),
                                             glm::perspective( glm::radians( 60.0f ), viewport.x / viewport.y, 0.1f, 100.0f ), viewport );
        }
        ~marquee_fixture() { registry.clear(); }

        entt::entity box_at( glm::vec3 p )
        {
            const entt::entity e = registry.create();
            registry.emplace<scene::transform>( e, scene::transform{ .position = p } );
            registry.emplace<scene::mesh_renderer>( e, scene::mesh_renderer{ .mesh = meshes.add( glm::vec3( -0.5f ), glm::vec3( 0.5f ) ) } );
            return e;
        }
        entt::entity light_at( glm::vec3 p )
        {
            const entt::entity e = registry.create();
            registry.emplace<scene::transform>( e, scene::transform{ .position = p } );
            registry.emplace<scene::point_light>( e );
            return e;
        }
        glm::vec2 screen( glm::vec3 p ) const { return *camera.to_screen( p ); }

        // from から to へドラッグする(途中の 1 フレームと離すフレーム)。held は押している修飾キー
        void drag( glm::vec2 from, glm::vec2 to, std::initializer_list<platform::key> held = {} )
        {
            frame( with_keys( press_at( from ), held ) );
            frame( with_keys( held_at( ( from + to ) * 0.5f ), held ) );
            frame( with_keys( held_at( to ), held ) );
            frame( with_keys( release_at( to ), held ) );
        }
        bool frame( const platform::input_state& input ) { return marquee.update( input, registry, components, camera, selected ); }

        scene::component_registry components;
        test_meshes meshes;
        entt::registry registry;
        ui::world_camera camera;
        editor::selection selected;
        editor::marquee_select marquee;
    };
}

TEST_CASE_FIXTURE( marquee_fixture, "marquee_candidates: メッシュは境界の箱の中心、形の無いものは位置。カメラの後ろと skip は選ばない" )
{
    const entt::entity left = box_at( glm::vec3( -2.0f, 0.0f, 0.0f ) );
    const entt::entity right = box_at( glm::vec3( 2.0f, 0.0f, 0.0f ) );
    const entt::entity lamp = light_at( glm::vec3( 0.0f, 1.0f, 0.0f ) );
    const entt::entity behind = light_at( glm::vec3( 0.0f, 0.0f, 20.0f ) );   // カメラの後ろ
    const entt::entity plain = registry.create();                             // 形もマークも無い
    registry.emplace<scene::transform>( plain );

    const ui::rect all{ glm::vec2( 0.0f ), viewport };
    std::vector<entt::entity> hits = editor::marquee_candidates( registry, components, camera, all );
    CHECK( std::ranges::find( hits, left ) != hits.end() );
    CHECK( std::ranges::find( hits, right ) != hits.end() );
    CHECK( std::ranges::find( hits, lamp ) != hits.end() );
    CHECK( std::ranges::find( hits, behind ) == hits.end() );
    CHECK( std::ranges::find( hits, plain ) == hits.end() );

    // 右の箱の端だけを囲んでも、中心が入らなければ選ばない
    const glm::vec2 c = screen( glm::vec3( 2.0f, 0.0f, 0.0f ) );
    hits = editor::marquee_candidates( registry, components, camera, { c + glm::vec2( 5.0f, -40.0f ), c + glm::vec2( 60.0f, 40.0f ) } );
    CHECK( hits.empty() );
    hits = editor::marquee_candidates( registry, components, camera, { c - glm::vec2( 10.0f ), c + glm::vec2( 10.0f ) } );
    CHECK( hits == std::vector{ right } );
    hits = editor::marquee_candidates( registry, components, camera, { c - glm::vec2( 10.0f ), c + glm::vec2( 10.0f ) }, right );
    CHECK( hits.empty() );
}

TEST_CASE_FIXTURE( marquee_fixture, "marquee_candidates: プレハブのパーツは一番外のインスタンスのルートに上げ、重なりは 1 つ" )
{
    test::prefab_library prefabs;
    const guid id{ 9, 3 };
    prefabs.add( id, "pair.nscene", R"({ "format": "ne.scene", "version": 1, "entities": [
        { "id": 1, "components": { "transform": {} } },
        { "id": 2, "parent": 1, "components": { "transform": { "position": [ -1, 0, 0 ] }, "point_light": {} } },
        { "id": 3, "parent": 1, "components": { "transform": { "position": [ 1, 0, 0 ] }, "point_light": {} } } ] })" );
    prefabs.open( components );
    const entt::entity root = scene::place_prefab( registry, prefabs.load( id ) );
    prefabs.build( registry, components );
    const std::vector<entt::entity> hits = editor::marquee_candidates( registry, components, camera, { glm::vec2( 0.0f ), viewport } );
    CHECK( hits == std::vector{ root } );
    registry.clear();
}

TEST_CASE_FIXTURE( marquee_fixture, "marquee_select: 動かしたら始め、選び直す・Shift で足す・Ctrl で外す。短いドラッグと Alt・右ボタンでは始めない" )
{
    const entt::entity left = box_at( glm::vec3( -2.0f, 0.0f, 0.0f ) );
    const entt::entity right = box_at( glm::vec3( 2.0f, 0.0f, 0.0f ) );
    const glm::vec2 l = screen( glm::vec3( -2.0f, 0.0f, 0.0f ) );
    const glm::vec2 r = screen( glm::vec3( 2.0f, 0.0f, 0.0f ) );

    // 短いドラッグはクリック(selection_picker が選ぶ)
    drag( l, l + glm::vec2( 2.0f, 0.0f ) );
    CHECK( selected.empty() );

    // 左の箱を囲む: 押したまま途中で選びが変わり、四角を出す
    frame( press_at( l - glm::vec2( 30.0f ) ) );
    frame( held_at( l + glm::vec2( 30.0f ) ) );
    CHECK( marquee.active() );
    REQUIRE( marquee.area() );
    CHECK( marquee.area()->min == l - glm::vec2( 30.0f ) );
    CHECK( selected.entities().size() == 1 );
    CHECK( ( selected.entity() == left ) );
    frame( release_at( l + glm::vec2( 30.0f ) ) );
    CHECK_FALSE( marquee.active() );
    CHECK_FALSE( marquee.area() );

    // Shift: 足す
    drag( r - glm::vec2( 30.0f ), r + glm::vec2( 30.0f ), { platform::key::shift } );
    CHECK( selected.size() == 2 );
    CHECK( ( selected.entity() == left ) );   // 主は前のまま
    // 何も押さずに右だけ: 選び直す
    drag( r - glm::vec2( 30.0f ), r + glm::vec2( 30.0f ) );
    CHECK( selected.entities().size() == 1 );
    CHECK( ( selected.entity() == right ) );
    // Ctrl: 外す
    selected.set( std::vector{ left, right }, left );
    drag( r - glm::vec2( 30.0f ), r + glm::vec2( 30.0f ), { platform::key::control } );
    CHECK( selected.entities().size() == 1 );
    CHECK( selected.contains( left ) );

    // Alt(回る)と右ボタン(カメラ)の間は始めない
    selected.clear();
    drag( l - glm::vec2( 30.0f ), l + glm::vec2( 30.0f ), { platform::key::alt } );
    CHECK( selected.empty() );
    platform::input_state camera_drag = held_at( l + glm::vec2( 30.0f ) );
    camera_drag.buttons_down.set( static_cast<u8>( platform::mouse_button::right ) );
    frame( press_at( l - glm::vec2( 30.0f ) ) );
    frame( camera_drag );
    CHECK_FALSE( marquee.active() );
    CHECK( selected.empty() );
}

TEST_CASE_FIXTURE( marquee_fixture, "marquee_select: Esc で取り消して押す前の選びに戻す" )
{
    const entt::entity left = box_at( glm::vec3( -2.0f, 0.0f, 0.0f ) );
    const entt::entity right = box_at( glm::vec3( 2.0f, 0.0f, 0.0f ) );
    selected.select( right );
    const glm::vec2 l = screen( glm::vec3( -2.0f, 0.0f, 0.0f ) );
    frame( press_at( l - glm::vec2( 30.0f ) ) );
    frame( held_at( l + glm::vec2( 30.0f ) ) );
    CHECK( ( selected.entity() == left ) );
    platform::input_state escape = held_at( l + glm::vec2( 30.0f ) );
    escape.keys_pressed.set( static_cast<u8>( platform::key::escape ) );
    CHECK( frame( escape ) );
    CHECK_FALSE( marquee.active() );
    CHECK( ( selected.entity() == right ) );
    CHECK( selected.size() == 1 );
    frame( release_at( l + glm::vec2( 30.0f ) ) );   // 離しても選び直さない
    CHECK( ( selected.entity() == right ) );
}
