// 親子関係(scene::set_parent など)とワールドのトランスフォーム(scene::world_transform)

#include "ne/anim/components.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"
#include "ne/scene/prefab.h"
#include "ne/scene/scene.h"
#include "ne/scene/scene_file.h"

#include <doctest/doctest.h>

#include <glm/gtc/quaternion.hpp>

#include <string>
#include <type_traits>
#include <vector>

using namespace ne;

namespace
{
    // エンジンが持つコンポーネントは、ユーザーのコードから作れず・コピーできず・書けない(コンパイル時に確認する)
    template <class T>
    constexpr bool pinned = !std::is_copy_constructible_v<T> && !std::is_move_constructible_v<T> && !std::is_copy_assignable_v<T> &&
                            !std::is_move_assignable_v<T>;
    template <class T>
    constexpr bool engine_owned = pinned<T> && !std::is_default_constructible_v<T> && entt::component_traits<T>::in_place_delete;
    static_assert( engine_owned<scene::hierarchy> && engine_owned<scene::world_transform> && engine_owned<scene::prefab_part> &&
                   engine_owned<scene::prefab_attachment> && engine_owned<scene::file_id> && engine_owned<anim::pose> );
    static_assert( !std::is_constructible_v<scene::world_transform, glm::mat4> );
    static_assert( !std::is_constructible_v<scene::prefab_part, entt::entity, u64> );
    static_assert( !std::is_constructible_v<scene::file_id, u64> );
    static_assert( !std::is_default_constructible_v<scene::detail::engine_component_key> );   // 鍵は中のエントリポイントだけが作れる
    static_assert( !std::is_default_constructible_v<engine_component_key<anim::detail::pose_access>> );

    template <class T>
    concept writable_parent = requires( T& h ) { h.parent() = entt::null; };
    static_assert( !writable_parent<scene::hierarchy> );

    const entt::entity none = entt::null;

    bool near( const glm::vec3& a, const glm::vec3& b, float eps = 1e-4f ) { return glm::all( glm::lessThan( glm::abs( a - b ), glm::vec3( eps ) ) ); }

    struct hierarchy_fixture
    {
        scene::scene world;
        entt::registry& registry = world.registry();

        entt::entity add( const glm::vec3& position, const glm::quat& rotation = glm::quat( 1.0f, 0.0f, 0.0f, 0.0f ), float scale = 1.0f )
        {
            const entt::entity e = registry.create();
            registry.emplace<scene::transform>( e, scene::transform{ .position = position, .rotation = rotation, .scale = glm::vec3( scale ) } );
            return e;
        }

        glm::vec3 world_position( entt::entity e ) const { return registry.get<scene::world_transform>( e ).position(); }

        void move( entt::entity e, const glm::vec3& position )
        {
            registry.patch<scene::transform>( e, [ & ]( scene::transform& t ) { t.position = position; } );
        }

        std::vector<entt::entity> children( entt::entity e ) const
        {
            std::vector<entt::entity> out;
            scene::for_each_child( registry, e, [ & ]( entt::entity c ) { out.push_back( c ); } );
            return out;
        }
    };
}

TEST_SUITE( "hierarchy" )
{
    TEST_CASE_FIXTURE( hierarchy_fixture, "子のワールドは親の行列 × ローカル。親を動かすと子も動く" )
    {
        const entt::entity parent = add( glm::vec3( 10.0f, 0.0f, 0.0f ), glm::angleAxis( glm::radians( 90.0f ), glm::vec3( 0, 1, 0 ) ), 2.0f );
        const entt::entity child = add( glm::vec3( 1.0f, 0.0f, 0.0f ) );
        CHECK( scene::set_parent( registry, child, parent, false ) );
        CHECK( world.update_world_transforms() == 2 );
        // 親の回転(Y 軸 90 度)で +X が -Z に、スケール 2 で距離が 2 倍
        CHECK( near( world_position( child ), glm::vec3( 10.0f, 0.0f, -2.0f ) ) );
        CHECK( near( scene::world_pose( registry, child ).position, world_position( child ) ) );

        move( parent, glm::vec3( 0.0f, 5.0f, 0.0f ) );
        world.update_world_transforms();
        CHECK( near( world_position( child ), glm::vec3( 0.0f, 5.0f, -2.0f ) ) );
    }

    TEST_CASE_FIXTURE( hierarchy_fixture, "keep_world: 付け替えてもワールドのトランスフォームを保つ(ローカルを直す)" )
    {
        const entt::entity a = add( glm::vec3( 5.0f, 0.0f, 0.0f ) );
        const entt::entity b = add( glm::vec3( 0.0f, 3.0f, 0.0f ), glm::angleAxis( glm::radians( 45.0f ), glm::vec3( 0, 0, 1 ) ), 0.5f );
        const entt::entity child = add( glm::vec3( 1.0f, 2.0f, 3.0f ) );
        CHECK( scene::set_parent( registry, child, a ) );
        world.update_world_transforms();
        CHECK( near( world_position( child ), glm::vec3( 1.0f, 2.0f, 3.0f ) ) );
        CHECK( near( registry.get<scene::transform>( child ).position, glm::vec3( -4.0f, 2.0f, 3.0f ) ) );

        CHECK( scene::set_parent( registry, child, b ) );
        world.update_world_transforms();
        CHECK( near( world_position( child ), glm::vec3( 1.0f, 2.0f, 3.0f ) ) );
        CHECK( scene::parent_of( registry, child ) == b );
        CHECK( children( a ).empty() );

        scene::detach( registry, child );
        world.update_world_transforms();
        CHECK( scene::parent_of( registry, child ) == none );
        CHECK( near( registry.get<scene::transform>( child ).position, glm::vec3( 1.0f, 2.0f, 3.0f ) ) );
        CHECK( children( b ).empty() );
    }

    TEST_CASE_FIXTURE( hierarchy_fixture, "循環になる付け方は拒む" )
    {
        const entt::entity a = add( glm::vec3( 0.0f ) );
        const entt::entity b = add( glm::vec3( 0.0f ) );
        const entt::entity c = add( glm::vec3( 0.0f ) );
        CHECK( scene::set_parent( registry, b, a ) );
        CHECK( scene::set_parent( registry, c, b ) );
        CHECK_FALSE( scene::set_parent( registry, a, c ) );
        CHECK_FALSE( scene::set_parent( registry, a, a ) );
        CHECK( scene::parent_of( registry, a ) == none );

        const entt::entity no_transform = registry.create();
        CHECK_FALSE( scene::set_parent( registry, no_transform, a ) );
    }

    TEST_CASE_FIXTURE( hierarchy_fixture, "子は付けた順に並び、外すと並びが詰まる" )
    {
        const entt::entity parent = add( glm::vec3( 0.0f ) );
        const entt::entity a = add( glm::vec3( 1.0f, 0.0f, 0.0f ) );
        const entt::entity b = add( glm::vec3( 2.0f, 0.0f, 0.0f ) );
        const entt::entity c = add( glm::vec3( 3.0f, 0.0f, 0.0f ) );
        for( const entt::entity e : { a, b, c } )
        {
            scene::set_parent( registry, e, parent );
        }
        CHECK( children( parent ) == std::vector{ a, b, c } );
        scene::detach( registry, b );
        CHECK( children( parent ) == std::vector{ a, c } );
        scene::detach( registry, a );
        CHECK( children( parent ) == std::vector{ c } );
    }

    TEST_CASE_FIXTURE( hierarchy_fixture, "変わったものと子孫だけを求め直す。祖先も変わっていれば1回にまとめる" )
    {
        // ルート → 深さ 50 の鎖と、関係の無いもの 100
        std::vector<entt::entity> chain{ add( glm::vec3( 0.0f ) ) };
        for( int i = 1; i < 50; ++i )
        {
            chain.push_back( add( glm::vec3( 1.0f, 0.0f, 0.0f ) ) );
            scene::set_parent( registry, chain.back(), chain[ chain.size() - 2 ], false );
        }
        for( int i = 0; i < 100; ++i )
        {
            add( glm::vec3( static_cast<float>( i ) ) );
        }
        CHECK( world.update_world_transforms() == 150 );
        CHECK( near( world_position( chain.back() ), glm::vec3( 49.0f, 0.0f, 0.0f ) ) );
        CHECK( world.update_world_transforms() == 0 );   // 何も変わらなければ何もしない

        move( chain[ 40 ], glm::vec3( 2.0f, 0.0f, 0.0f ) );
        CHECK( world.update_world_transforms() == 10 );   // 40〜49
        CHECK( near( world_position( chain.back() ), glm::vec3( 50.0f, 0.0f, 0.0f ) ) );

        move( chain[ 10 ], glm::vec3( 2.0f, 0.0f, 0.0f ) );
        move( chain[ 20 ], glm::vec3( 2.0f, 0.0f, 0.0f ) );
        CHECK( world.update_world_transforms() == 40 );   // 10〜49 を1回ずつ
        CHECK( near( world_position( chain.back() ), glm::vec3( 52.0f, 0.0f, 0.0f ) ) );
    }

    TEST_CASE_FIXTURE( hierarchy_fixture, "親を消すと子はルートになり、ワールドのトランスフォームを保つ。destroy_recursive は子孫も消す" )
    {
        const entt::entity parent = add( glm::vec3( 10.0f, 0.0f, 0.0f ) );
        const entt::entity a = add( glm::vec3( 1.0f, 0.0f, 0.0f ) );
        const entt::entity b = add( glm::vec3( 2.0f, 0.0f, 0.0f ) );
        scene::set_parent( registry, a, parent, false );
        scene::set_parent( registry, b, parent, false );
        world.update_world_transforms();

        registry.destroy( parent );
        CHECK( scene::parent_of( registry, a ) == none );
        CHECK( scene::parent_of( registry, b ) == none );
        CHECK( near( registry.get<scene::transform>( a ).position, glm::vec3( 11.0f, 0.0f, 0.0f ) ) );
        world.update_world_transforms();
        CHECK( near( world_position( b ), glm::vec3( 12.0f, 0.0f, 0.0f ) ) );

        const entt::entity root = add( glm::vec3( 0.0f ) );
        const entt::entity mid = add( glm::vec3( 0.0f ) );
        const entt::entity leaf = add( glm::vec3( 0.0f ) );
        scene::set_parent( registry, mid, root );
        scene::set_parent( registry, leaf, mid );
        scene::set_parent( registry, a, root );
        scene::destroy_recursive( registry, root );
        CHECK_FALSE( registry.valid( root ) );
        CHECK_FALSE( registry.valid( mid ) );
        CHECK_FALSE( registry.valid( leaf ) );
        CHECK_FALSE( registry.valid( a ) );
        CHECK( registry.valid( b ) );
        registry.clear();   // 親子が残っていても消せる
    }

    TEST_CASE( "scene を通さない registry でも、親を消すと子はルートになり、今のワールドのトランスフォームを保つ" )
    {
        entt::registry registry;
        const auto add = [ & ]( const glm::vec3& position ) {
            const entt::entity e = registry.create();
            registry.emplace<scene::transform>( e, scene::transform{ .position = position } );
            return e;
        };
        const entt::entity grand = add( glm::vec3( 100.0f, 0.0f, 0.0f ) );
        const entt::entity parent = add( glm::vec3( 10.0f, 0.0f, 0.0f ) );
        const entt::entity a = add( glm::vec3( 1.0f, 0.0f, 0.0f ) );
        const entt::entity b = add( glm::vec3( 2.0f, 0.0f, 0.0f ) );
        scene::set_parent( registry, parent, grand, false );
        scene::set_parent( registry, a, parent, false );
        scene::set_parent( registry, b, parent, false );
        registry.patch<scene::transform>( grand, []( scene::transform& t ) { t.position.y = 5.0f; } );   // 消す直前の動きも保つ

        registry.destroy( parent );
        CHECK( scene::parent_of( registry, a ) == none );
        CHECK( scene::parent_of( registry, b ) == none );
        CHECK( near( registry.get<scene::transform>( a ).position, glm::vec3( 111.0f, 5.0f, 0.0f ) ) );
        CHECK( near( registry.get<scene::transform>( b ).position, glm::vec3( 112.0f, 5.0f, 0.0f ) ) );
        int count = 0;
        scene::for_each_child( registry, grand, [ & ]( entt::entity ) { ++count; } );
        CHECK( count == 0 );

        scene::set_parent( registry, b, a );
        registry.destroy( a );
        CHECK( scene::parent_of( registry, b ) == none );
        CHECK( near( registry.get<scene::transform>( b ).position, glm::vec3( 112.0f, 5.0f, 0.0f ) ) );
    }

    TEST_CASE_FIXTURE( hierarchy_fixture, "描画の差分: 親を動かすと、mesh_renderer を持つ子が差分に入る" )
    {
        const entt::entity parent = add( glm::vec3( 0.0f ) );
        const entt::entity child = add( glm::vec3( 0.0f, 1.0f, 0.0f ) );
        registry.emplace<scene::mesh_renderer>( child );   // メッシュが空なので差分では「描画対象でない」
        scene::set_parent( registry, child, parent, false );
        (void)world.extract_changes();
        CHECK_FALSE( world.has_changes() );

        move( parent, glm::vec3( 3.0f, 0.0f, 0.0f ) );   // 親は描画されないが、子のワールドが変わる
        CHECK_FALSE( world.has_changes() );               // 求め直すまでは差分にならない
        world.update_world_transforms();
        CHECK( world.has_changes() );
        const scene::scene_delta delta = world.extract_changes();
        CHECK( delta.removed == std::vector{ child } );   // 空のメッシュは removed(描画するものなら updated)
        CHECK( near( world_position( child ), glm::vec3( 3.0f, 1.0f, 0.0f ) ) );
    }

    TEST_CASE_FIXTURE( hierarchy_fixture, "remove<hierarchy>(): 並びを直し、自分と子はルートになってワールドのトランスフォームを保つ" )
    {
        const entt::entity root = add( glm::vec3( 10.0f, 0.0f, 0.0f ) );
        const entt::entity a = add( glm::vec3( 1.0f, 0.0f, 0.0f ) );
        const entt::entity b = add( glm::vec3( 2.0f, 0.0f, 0.0f ) );
        const entt::entity c = add( glm::vec3( 3.0f, 0.0f, 0.0f ) );
        const entt::entity grandchild = add( glm::vec3( 0.0f, 1.0f, 0.0f ) );
        for( const entt::entity child : { a, b, c } )
        {
            scene::set_parent( registry, child, root, false );
        }
        scene::set_parent( registry, grandchild, b, false );
        world.update_world_transforms();

        registry.remove<scene::hierarchy>( b );   // 真ん中の子
        CHECK( children( root ) == std::vector{ a, c } );
        CHECK( registry.get<scene::hierarchy>( a ).next() == c );
        CHECK( registry.get<scene::hierarchy>( c ).previous() == a );
        CHECK( scene::parent_of( registry, grandchild ) == none );
        world.update_world_transforms();
        CHECK( near( world_position( grandchild ), glm::vec3( 12.0f, 1.0f, 0.0f ) ) );   // 前のワールドのトランスフォーム
        CHECK( near( world_position( b ), glm::vec3( 12.0f, 0.0f, 0.0f ) ) );
        CHECK( scene::parent_of( registry, b ) == none );
    }

    TEST_CASE_FIXTURE( hierarchy_fixture, "remove<world_transform>(): 次の update_world_transforms() で作り直し、描画の差分に入る" )
    {
        const entt::entity e = add( glm::vec3( 1.0f, 2.0f, 3.0f ) );
        registry.emplace<scene::mesh_renderer>( e );
        (void)world.extract_changes();
        registry.remove<scene::world_transform>( e );
        CHECK( world.update_world_transforms() == 1 );
        CHECK( near( world_position( e ), glm::vec3( 1.0f, 2.0f, 3.0f ) ) );
        CHECK( world.has_changes() );
    }

    TEST_CASE( "decompose: 位置・回転・スケールに戻す" )
    {
        const scene::transform t{ .position = glm::vec3( 1.0f, -2.0f, 3.0f ),
                                  .rotation = glm::normalize( glm::quat( 0.9f, 0.1f, -0.3f, 0.2f ) ),
                                  .scale = glm::vec3( 2.0f, 0.5f, 3.0f ) };
        const scene::transform back = scene::decompose( t.matrix() );
        CHECK( near( back.position, t.position ) );
        CHECK( near( back.scale, t.scale ) );
        CHECK( std::abs( glm::dot( back.rotation, t.rotation ) ) == doctest::Approx( 1.0f ) );
    }

    TEST_CASE( "world_transform: 位置と前の向きと分解" )
    {
        scene::scene s;
        entt::registry& registry = s.registry();
        const scene::transform t{ .position = glm::vec3( 1.0f, -2.0f, 3.0f ), .rotation = glm::angleAxis( 0.7f, glm::normalize( glm::vec3( 1, 2, 3 ) ) ) };
        const entt::entity e = registry.create();
        registry.emplace<scene::transform>( e, t );
        s.update_world_transforms();
        const scene::world_transform& w = registry.get<scene::world_transform>( e );
        CHECK( near( w.position(), t.position ) );
        CHECK( near( w.forward(), t.rotation * glm::vec3( 0, 0, -1 ) ) );
        CHECK( near( w.decompose().position, t.position ) );
    }
}

TEST_CASE( "find_by_name: 名前が同じなら作った順で最初のもの、無ければ null" )
{
    entt::registry registry;
    const entt::entity first = registry.create();
    const entt::entity other = registry.create();
    const entt::entity second = registry.create();
    registry.emplace<scene::entity_name>( second, "箱" );
    registry.emplace<scene::entity_name>( other, "床" );
    registry.emplace<scene::entity_name>( first, "箱" );
    CHECK( ( scene::find_by_name( registry, "箱" ) == first ) );
    CHECK( ( scene::find_by_name( registry, "床" ) == other ) );
    CHECK( ( scene::find_by_name( registry, "空" ) == entt::null ) );
}

namespace
{
    std::vector<entt::entity> children_of( const entt::registry& registry, entt::entity parent )
    {
        std::vector<entt::entity> out;
        scene::for_each_child( registry, parent, [ & ]( entt::entity c ) { out.push_back( c ); } );
        return out;
    }
}

TEST_CASE( "set_parent( before ) / sibling_index / move_to_index: 兄弟の並びを決める" )
{
    entt::registry registry;
    const auto make = [ & ] {
        const entt::entity e = registry.create();
        registry.emplace<scene::transform>( e );
        return e;
    };
    const entt::entity parent = make();
    const entt::entity a = make();
    const entt::entity b = make();
    const entt::entity c = make();
    REQUIRE( scene::set_parent( registry, a, parent ) );
    REQUIRE( scene::set_parent( registry, c, parent ) );
    REQUIRE( scene::set_parent( registry, b, parent, true, c ) );   // a b c
    CHECK( ( children_of( registry, parent ) == std::vector{ a, b, c } ) );
    CHECK( scene::sibling_index( registry, a ) == 0 );
    CHECK( scene::sibling_index( registry, c ) == 2 );
    CHECK( ( scene::child_at( registry, parent, 1 ) == b ) );
    CHECK( ( scene::child_at( registry, parent, 3 ) == entt::null ) );

    // 同じ親: before があれば並びだけ変える
    CHECK( scene::set_parent( registry, c, parent, true, a ) );   // c a b
    CHECK( ( children_of( registry, parent ) == std::vector{ c, a, b } ) );
    CHECK( scene::set_parent( registry, c, parent ) );   // before が無ければ動かさない
    CHECK( ( children_of( registry, parent ) == std::vector{ c, a, b } ) );

    CHECK( scene::move_to_index( registry, c, 2 ) );   // a b c
    CHECK( ( children_of( registry, parent ) == std::vector{ a, b, c } ) );
    CHECK( scene::move_to_index( registry, a, 9 ) );   // b c a(大きすぎれば最後)
    CHECK( ( children_of( registry, parent ) == std::vector{ b, c, a } ) );
    CHECK( scene::move_to_index( registry, a, 0 ) );   // a b c
    CHECK( ( children_of( registry, parent ) == std::vector{ a, b, c } ) );
    CHECK( ( registry.get<scene::hierarchy>( a ).previous() == entt::null ) );
    CHECK( ( registry.get<scene::hierarchy>( c ).previous() == b ) );

    // before が親の子でない・自分自身なら失敗
    const entt::entity other = make();
    CHECK_FALSE( scene::set_parent( registry, other, parent, true, other ) );
    CHECK_FALSE( scene::set_parent( registry, other, parent, true, parent ) );
    CHECK( scene::sibling_index( registry, other ) == 1 );   // ルートの並び: parent, other

    // 別の親から before の前に入れる
    CHECK( scene::set_parent( registry, other, parent, true, b ) );   // a other b c
    CHECK( ( children_of( registry, parent ) == std::vector{ a, other, b, c } ) );
}

TEST_CASE( "roots: ルートの並び。決めていなければ番号の順、before と move_to_index で並べ替え、外すと最後、保存と読み込みで保つ" )
{
    scene::component_registry components;
    scene::register_components( components );
    entt::registry registry;
    const auto make = [ & ]( const char* name ) {
        const entt::entity e = registry.create();
        registry.emplace<scene::entity_name>( e, name );
        registry.emplace<scene::transform>( e );
        return e;
    };
    const entt::entity a = make( "A" );
    const entt::entity b = make( "B" );
    const entt::entity c = make( "C" );
    const auto names = [ & ] {
        std::vector<std::string> out;
        for( const entt::entity e : scene::roots( registry ) )
        {
            out.push_back( registry.get<scene::entity_name>( e ).value );
        }
        return out;
    };
    CHECK( ( names() == std::vector<std::string>{ "A", "B", "C" } ) );
    CHECK( scene::set_parent( registry, c, entt::null, true, a ) );
    CHECK( ( names() == std::vector<std::string>{ "C", "A", "B" } ) );
    CHECK( scene::sibling_index( registry, b ) == 2 );
    CHECK( ( scene::child_at( registry, entt::null, 1 ) == a ) );
    CHECK( scene::move_to_index( registry, c, 1 ) );
    CHECK( ( names() == std::vector<std::string>{ "A", "C", "B" } ) );
    CHECK( scene::move_to_index( registry, a, 99 ) );
    CHECK( ( names() == std::vector<std::string>{ "C", "B", "A" } ) );
    // 何度も同じ所に入れても(キーが詰まっても)並びを保つ
    for( int i = 0; i < 80; ++i )
    {
        CHECK( scene::move_to_index( registry, i % 2 == 0 ? a : b, 1 ) );
    }
    CHECK( ( names() == std::vector<std::string>{ "C", "B", "A" } ) );

    // 子にして外すと、ルートの最後
    REQUIRE( scene::set_parent( registry, c, a ) );
    CHECK( ( names() == std::vector<std::string>{ "B", "A" } ) );
    scene::detach( registry, c );
    CHECK( ( names() == std::vector<std::string>{ "B", "A", "C" } ) );

    // 保存と読み込み: 作り直すと番号の順が変わっても、ファイルの順に並ぶ
    const std::string text = scene::save_scene( registry, components );
    registry.clear();
    REQUIRE( scene::load_scene( text, registry, components ) );
    CHECK( ( names() == std::vector<std::string>{ "B", "A", "C" } ) );
    CHECK( scene::save_scene( registry, components ) == text );
}
