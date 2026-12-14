// クリックで選ぶ: クリックとドラッグの見分け、結果の受け取り、プレハブのルートからパーツへ、場所だけのもの(marker)の画面の上の当たり

#include "ne/editor/selection.h"
#include "ne/editor/selection_picker.h"
#include "ne/core/math.h"
#include "ne/scene/camera.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"
#include "ne/scene/prefab.h"
#include "support/pointer_input.h"

#include "scene/component_access.h"

#include <doctest/doctest.h>

#include <algorithm>

#include <glm/gtc/matrix_transform.hpp>

using namespace ne;
using namespace ne::test;

namespace
{
    // 原点から -Z を見るカメラ(800 × 600)
    ui::world_camera front_camera()
    {
        return ui::world_camera::from( glm::lookAt( glm::vec3( 0.0f ), glm::vec3( 0.0f, 0.0f, -1.0f ), glm::vec3( 0.0f, 1.0f, 0.0f ) ),
                                       math::perspective_reversed_z( glm::radians( 60.0f ), 800.0f / 600.0f, 0.1f ), glm::vec2( 800.0f, 600.0f ) );
    }

    // 要求(view_parameters の render::picking)
    std::vector<render::pick_request> requests_of( const render::view_parameters& parameters )
    {
        const render::picking* picking = parameters.find<render::picking>();
        return picking ? picking->requests : std::vector<render::pick_request>{};
    }

    // 描画の結果(view_outputs の render::pick_hits)
    render::view_outputs outputs_of( const render::pick_hit& hit )
    {
        render::view_outputs outputs;
        outputs.get<render::pick_hits>().hits.push_back( hit );
        return outputs;
    }

    struct picker_fixture
    {
        picker_fixture() { scene::register_components( components ); }

        // press → release のクリック。要求を返す(無ければ空)
        std::vector<render::pick_request> click( glm::vec2 from, glm::vec2 to, bool alt = false )
        {
            render::view_parameters parameters;
            platform::input_state down = press_at( from );
            platform::input_state up = release_at( to );
            if( alt )
            {
                up.keys_down.set( static_cast<u8>( platform::key::alt ) );
            }
            picker.update( registry, components, down, camera, parameters );
            picker.update( registry, components, up, camera, parameters );
            return requests_of( parameters );
        }

        entt::registry registry;
        scene::component_registry components;
        ui::world_camera camera = front_camera();
        editor::selection_picker picker;
    };
}

TEST_CASE_FIXTURE( picker_fixture, "selection_picker: ほとんど動かさずに離せばクリック。ドラッグ・右ボタンを押している間は選ばない" )
{
    const std::vector<render::pick_request> requests = click( glm::vec2( 100.0f, 100.0f ), glm::vec2( 102.0f, 101.0f ) );
    REQUIRE( requests.size() == 1 );
    CHECK( requests[ 0 ].pixel == glm::vec2( 102.0f, 101.0f ) );
    CHECK( picker.waiting() );

    CHECK( click( glm::vec2( 100.0f, 100.0f ), glm::vec2( 140.0f, 100.0f ) ).empty() );   // ドラッグ

    render::view_parameters none;
    platform::input_state same_frame = click_at( glm::vec2( 50.0f ) );
    picker.update( registry, components, same_frame, camera, none );
    CHECK( requests_of( none ).size() == 1 );   // 1 フレームの中で押して離した

    none = {};
    platform::input_state camera_drag = click_at( glm::vec2( 50.0f ) );
    camera_drag.buttons_down.set( static_cast<u8>( platform::mouse_button::right ) );
    picker.update( registry, components, camera_drag, camera, none );
    CHECK( requests_of( none ).empty() );
}

TEST_CASE_FIXTURE( picker_fixture, "selection_picker: 待っているクリックの結果だけを受け取り、何も無ければ選びを外す" )
{
    const entt::entity mesh = registry.create();
    registry.emplace<scene::transform>( mesh );

    const u64 first = click( glm::vec2( 10.0f ), glm::vec2( 10.0f ) ).front().id;
    const u64 second = click( glm::vec2( 20.0f ), glm::vec2( 20.0f ) ).front().id;   // 前のクリックを捨てる
    const render::pick_hit old_hit{ .id = first, .entity = mesh };
    CHECK_FALSE( picker.receive( registry, outputs_of( old_hit ), entt::null ) );
    const render::pick_hit hit{ .id = second, .entity = mesh, .position = glm::vec3( 0.0f, 0.0f, -5.0f ) };
    const auto chosen = picker.receive( registry, outputs_of( hit ), entt::null );
    REQUIRE( chosen );
    CHECK( *chosen == mesh );
    CHECK_FALSE( picker.waiting() );

    const u64 third = click( glm::vec2( 30.0f ), glm::vec2( 30.0f ) ).front().id;
    const render::pick_hit miss{ .id = third };
    const auto cleared = picker.receive( registry, outputs_of( miss ), mesh );
    REQUIRE( cleared );
    CHECK( ( *cleared == entt::null ) );

    // 結果が届くまでに消えたエンティティは選ばない
    const u64 fourth = click( glm::vec2( 30.0f ), glm::vec2( 30.0f ) ).front().id;
    registry.destroy( mesh );
    const render::pick_hit stale{ .id = fourth, .entity = mesh };
    CHECK( ( *picker.receive( registry, outputs_of( stale ), entt::null ) == entt::null ) );
}

TEST_CASE_FIXTURE( picker_fixture, "prefab_aware_selection: 最初は一番外のルート、同じインスタンスの中を選んでいればパーツ、Alt ならパーツ" )
{
    const entt::entity root = registry.create();
    registry.emplace<scene::prefab_instance>( root );
    const entt::entity nested = registry.create();   // 中のプレハブのルート(外のパーツ)
    registry.emplace<scene::prefab_instance>( nested );
    using access = scene::detail::scene_component_access;   // ウィジェットのマークはエンジンが付ける(テストは中のエントリポイントで)
    access::set_prefab_part( registry, nested, root, 2 );
    const entt::entity bulb = registry.create();
    access::set_prefab_part( registry, bulb, nested, 20 );
    const entt::entity other = registry.create();
    access::set_prefab_part( registry, other, root, 3 );
    const entt::entity plain = registry.create();

    CHECK( editor::prefab_aware_selection( registry, bulb, entt::null ) == root );
    CHECK( editor::prefab_aware_selection( registry, bulb, plain ) == root );
    CHECK( editor::prefab_aware_selection( registry, bulb, root ) == bulb );
    CHECK( editor::prefab_aware_selection( registry, bulb, other ) == bulb );   // 同じインスタンスの別のパーツ
    CHECK( editor::prefab_aware_selection( registry, bulb, entt::null, true ) == bulb );
    CHECK( editor::prefab_aware_selection( registry, plain, entt::null ) == plain );

    // selection_picker も同じ決まり(Alt)
    const u64 id = click( glm::vec2( 10.0f ), glm::vec2( 10.0f ), true ).front().id;
    const render::pick_hit hit{ .id = id, .entity = bulb, .position = glm::vec3( 0.0f, 0.0f, -3.0f ) };
    CHECK( *picker.receive( registry, outputs_of( hit ), entt::null ) == bulb );
}

TEST_CASE_FIXTURE( picker_fixture, "selection_picker: メッシュの無い場所だけのもの(marker)は画面の上の位置で当て、メッシュより手前ならそれを選ぶ" )
{
    const entt::entity light = registry.create();
    registry.emplace<scene::transform>( light, scene::transform{ .position = glm::vec3( 0.0f, 0.0f, -4.0f ) } );
    registry.emplace<scene::point_light>( light );
    const entt::entity app_camera = registry.create();   // skip(アプリのカメラ)
    registry.emplace<scene::transform>( app_camera, scene::transform{ .position = glm::vec3( 0.0f, 0.0f, -2.0f ) } );
    registry.emplace<scene::camera>( app_camera );
    const entt::entity wall = registry.create();
    registry.emplace<scene::transform>( wall );
    const entt::entity group = registry.create();   // marker のコンポーネントを持たないものはマークにならない
    registry.emplace<scene::transform>( group, scene::transform{ .position = glm::vec3( 0.0f, 0.0f, -3.0f ) } );

    CHECK( components.find( "point_light" )->traits.marker );
    CHECK_FALSE( components.find( "transform" )->traits.marker );
    const glm::vec2 center = *camera.to_screen( glm::vec3( 0.0f, 0.0f, -4.0f ) );
    render::view_parameters requests;
    picker.update( registry, components, click_at( center + glm::vec2( 5.0f, 0.0f ) ), camera, requests, app_camera );
    REQUIRE( requests_of( requests ).size() == 1 );

    // 奥の壁(10 m)より光(4 m)が手前
    const render::pick_hit far_wall{ .id = requests_of( requests )[ 0 ].id, .entity = wall, .position = glm::vec3( 0.0f, 0.0f, -10.0f ) };
    CHECK( *picker.receive( registry, outputs_of( far_wall ), entt::null ) == light );

    // 手前の壁(1 m)ならメッシュ
    requests = {};
    picker.update( registry, components, click_at( center ), camera, requests, app_camera );
    const render::pick_hit near_wall{ .id = requests_of( requests )[ 0 ].id, .entity = wall, .position = glm::vec3( 0.0f, 0.0f, -1.0f ) };
    CHECK( *picker.receive( registry, outputs_of( near_wall ), entt::null ) == wall );

    // 何も描かれていなくても光は当たる。離れた所は当たらない
    requests = {};
    picker.update( registry, components, click_at( center ), camera, requests, app_camera );
    const render::pick_hit nothing{ .id = requests_of( requests )[ 0 ].id };
    CHECK( *picker.receive( registry, outputs_of( nothing ), entt::null ) == light );
    requests = {};
    picker.update( registry, components, click_at( center + glm::vec2( 40.0f, 0.0f ) ), camera, requests, app_camera );
    const render::pick_hit away{ .id = requests_of( requests )[ 0 ].id };
    CHECK( ( *picker.receive( registry, outputs_of( away ), entt::null ) == entt::null ) );
}

TEST_CASE( "outline_targets: 選んだものと、その子孫のうちメッシュを持つもの" )
{
    entt::registry registry;
    const auto make = [ & ]( bool mesh ) {
        const entt::entity e = registry.create();
        registry.emplace<scene::transform>( e );
        if( mesh )
        {
            registry.emplace<scene::mesh_renderer>( e );
        }
        return e;
    };
    const entt::entity group = make( false );   // メッシュの無い親(プレハブのルートやグループ)
    const entt::entity a = make( true );
    const entt::entity b = make( true );
    const entt::entity empty = make( false );
    const entt::entity grandchild = make( true );
    const entt::entity outside = make( true );
    REQUIRE( scene::set_parent( registry, a, group ) );
    REQUIRE( scene::set_parent( registry, b, group ) );
    REQUIRE( scene::set_parent( registry, empty, group ) );
    REQUIRE( scene::set_parent( registry, grandchild, empty ) );

    std::vector<entt::entity> targets = editor::outline_targets( registry, group );
    std::ranges::sort( targets );
    std::vector<entt::entity> expected{ a, b, grandchild };
    std::ranges::sort( expected );
    CHECK( targets == expected );
    CHECK( editor::outline_targets( registry, outside ) == std::vector<entt::entity>{ outside } );
    CHECK( editor::outline_targets( registry, empty ) == std::vector<entt::entity>{ grandchild } );
    CHECK( editor::outline_targets( registry, entt::null ).empty() );
}

TEST_CASE( "selection: 1 つ選ぶ・足す・外す・範囲、主、消したものを外す、先祖を選んでいないもの" )
{
    entt::registry registry;
    const auto make = [ & ]( entt::entity parent = entt::null ) {
        const entt::entity e = registry.create();
        registry.emplace<scene::transform>( e );
        if( parent != entt::null )
        {
            REQUIRE( scene::set_parent( registry, e, parent ) );
        }
        return e;
    };
    const entt::entity a = make();
    const entt::entity a1 = make( a );
    const entt::entity b = make();
    editor::selection s;
    CHECK( s.empty() );
    s.select( a );
    const u64 r = s.revision();
    s.select( a );
    CHECK( s.revision() == r );   // 変わらなければ増えない
    s.toggle( b );
    CHECK( s.size() == 2 );
    CHECK( ( s.entity() == b ) );
    s.toggle( b );   // 主を外すと残りの最後が主
    CHECK( ( s.entity() == a ) );
    s.add( a1 );
    s.add( b );
    CHECK( ( s.entity() == b ) );
    CHECK( s.contains( a1 ) );
    CHECK( ( s.roots( registry ) == std::vector<entt::entity>{ a, b } ) );   // a1 は a と一緒

    s.set( std::vector<entt::entity>{ b, a, b, entt::null }, a );
    CHECK( s.size() == 2 );
    CHECK( ( s.entity() == a ) );
    registry.destroy( a );
    s.validate( registry );
    CHECK( s.size() == 1 );
    CHECK( ( s.entity() == b ) );
    s.clear();
    CHECK( s.empty() );
    CHECK( ( s.entity() == entt::null ) );
}
