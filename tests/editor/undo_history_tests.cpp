// 元に戻す・やり直す(engine/src/editor/undo_history.h)と、1 つのエンティティのコピー(ne/scene/entity_state.h)

#include "editor/entity_duplicate.h"
#include "editor/undo_history.h"
#include "ne/scene/camera.h"
#include "ne/scene/components.h"
#include "ne/scene/entity_state.h"
#include "ne/scene/hierarchy.h"
#include "ne/scene/prefab.h"
#include "ne/scene/scene_file.h"
#include "support/prefab_library.h"

#include <doctest/doctest.h>

#include <string>
#include <vector>

using namespace ne;
using editor::undo_kind;

namespace
{
    struct undo_fixture
    {
        undo_fixture() { scene::register_components( components ); }

        entt::entity make( std::string name, entt::entity parent = entt::null, glm::vec3 position = glm::vec3( 0.0f ) )
        {
            const entt::entity e = registry.create();
            registry.emplace<scene::entity_name>( e, std::move( name ) );
            registry.emplace<scene::transform>( e, scene::transform{ .position = position } );
            if( parent != entt::null )
            {
                REQUIRE( scene::set_parent( registry, e, parent, false ) );
            }
            return e;
        }
        void move( entt::entity e, float x )
        {
            registry.patch<scene::transform>( e, [ x ]( scene::transform& t ) { t.position.x = x; } );
        }
        std::string text() const { return scene::save_scene( registry, components ); }
        entt::entity named( std::string_view name ) const { return scene::find_by_name( registry, name ); }

        scene::component_registry components;
        entt::registry registry;
    };
}

TEST_CASE_FIXTURE( undo_fixture, "entity_state: 値をコピーして戻す。コピーに無いコンポーネントは外す" )
{
    const entt::entity e = make( "箱", entt::null, glm::vec3( 1, 2, 3 ) );
    registry.emplace<scene::point_light>( e, scene::point_light{ .range = 4.0f } );
    const scene::entity_state_codec codec( registry );
    const scene::entity_state before = codec.capture( registry, components, e );
    REQUIRE( before.find( "transform" ) );
    CHECK( before.find( "name" ) );
    CHECK_FALSE( before.prefab );

    move( e, 9.0f );
    registry.remove<scene::point_light>( e );
    registry.emplace<scene::camera>( e );
    CHECK_FALSE( codec.capture( registry, components, e ) == before );
    REQUIRE( codec.restore( before, registry, components, e ) );
    CHECK( registry.get<scene::transform>( e ).position == glm::vec3( 1, 2, 3 ) );
    CHECK( registry.get<scene::point_light>( e ).range == 4.0f );
    CHECK_FALSE( registry.all_of<scene::camera>( e ) );
    CHECK( codec.capture( registry, components, e ) == before );
}

TEST_CASE_FIXTURE( undo_fixture, "undo_history: 値の変更を戻してやり直す。押している間の変化は 1 つの操作にまとめる" )
{
    const entt::entity box = make( "箱" );
    editor::undo_history history( registry, components );
    const std::string original = text();

    // ドラッグ: 3 フレームの変化を 1 つに
    for( float x : { 1.0f, 2.0f, 3.0f } )
    {
        move( box, x );
        history.update( true );
    }
    CHECK_FALSE( history.can_undo() );
    history.update( false );
    REQUIRE( history.can_undo() );
    CHECK( history.size() == 1 );
    CHECK( history.next_undo()->kind == undo_kind::transform );
    const std::string moved = text();

    CHECK( ( history.undo() == box ) );
    CHECK( text() == original );
    CHECK( history.can_redo() );
    history.update( false );   // 戻した変化は記録しない
    CHECK( history.size() == 1 );
    CHECK( ( history.redo() == box ) );
    CHECK( text() == moved );

    registry.replace<scene::entity_name>( box, "大きな箱" );
    history.update( false );
    CHECK( history.next_undo()->kind == undo_kind::rename );
    registry.emplace<scene::point_light>( box );
    history.update( false );
    CHECK( history.next_undo()->kind == undo_kind::component );
    CHECK( history.next_undo()->component == "point_light" );
    move( box, 3.0f );   // 同じ値: 操作にしない
    history.update( false );
    CHECK( history.size() == 3 );
}

TEST_CASE_FIXTURE( undo_fixture, "undo_history: 作成と削除(部分木)を戻すと、消したものを親につないで作り直す" )
{
    const entt::entity root = make( "ルート" );
    editor::undo_history history( registry, components );

    const entt::entity parent = make( "親", root, glm::vec3( 1, 0, 0 ) );
    make( "子", parent, glm::vec3( 0, 2, 0 ) );
    history.update( false );
    CHECK( history.next_undo()->kind == undo_kind::create );
    const std::string created = text();
    history.undo();
    CHECK( ( named( "親" ) == entt::null ) );
    CHECK( ( named( "子" ) == entt::null ) );
    history.redo();
    REQUIRE( ( named( "子" ) != entt::null ) );
    CHECK( ( scene::parent_of( registry, named( "子" ) ) == named( "親" ) ) );
    CHECK( ( scene::parent_of( registry, named( "親" ) ) == root ) );

    scene::destroy_recursive( registry, named( "親" ) );
    history.update( false );
    CHECK( history.next_undo()->kind == undo_kind::destroy );
    history.undo();
    REQUIRE( ( named( "子" ) != entt::null ) );
    CHECK( ( scene::parent_of( registry, named( "子" ) ) == named( "親" ) ) );
    CHECK( ( scene::parent_of( registry, named( "親" ) ) == root ) );
    CHECK( registry.get<scene::transform>( named( "子" ) ).position == glm::vec3( 0, 2, 0 ) );   // ローカルのまま
    CHECK( text() == created );

    // 作り直したものを、さらに前の操作で消せる(番号を付け替えてある)
    history.undo();
    CHECK( ( named( "親" ) == entt::null ) );
    CHECK_FALSE( history.can_undo() );
}

TEST_CASE_FIXTURE( undo_fixture, "undo_history: 親の付け替えを戻す。新しい操作でやり直しを捨て、上限を超えた古いものを捨てる" )
{
    const entt::entity a = make( "a", entt::null, glm::vec3( 1, 0, 0 ) );
    const entt::entity b = make( "b", entt::null, glm::vec3( 0, 0, 5 ) );
    editor::undo_history history( registry, components, 3 );
    REQUIRE( scene::set_parent( registry, b, a, true ) );
    history.update( false );
    CHECK( history.next_undo()->kind == undo_kind::reparent );
    history.undo();
    CHECK( ( scene::parent_of( registry, b ) == entt::null ) );
    CHECK( registry.get<scene::transform>( b ).position == glm::vec3( 0, 0, 5 ) );
    CHECK( history.can_redo() );
    move( a, 2.0f );
    history.update( false );
    CHECK_FALSE( history.can_redo() );   // やり直しは捨てた

    for( float x : { 3.0f, 4.0f, 5.0f } )
    {
        move( a, x );
        history.update( false );
    }
    CHECK( history.size() == 3 );
    while( history.can_undo() )
    {
        history.undo();
    }
    CHECK( registry.get<scene::transform>( a ).position.x == doctest::Approx( 2.0f ) );   // 古い 1 つは捨てた
}

TEST_CASE_FIXTURE( undo_fixture, "undo_history: 記録しない間(プレイしている間)は残さず、シーンを作り直したら番号を付け替えて続けて戻せる" )
{
    const entt::entity box = make( "箱" );
    editor::undo_history history( registry, components );
    move( box, 1.0f );
    history.update( false );

    // 再生: シーンを残して、プレイして、戻す
    history.set_recording( false );
    std::vector<entt::entity> saved;
    const std::string snapshot = scene::save_scene( registry, components, &saved );
    move( box, 50.0f );
    make( "弾" );
    history.update( false );
    registry.clear();
    auto loaded = scene::load_scene( snapshot, registry, components );
    REQUIRE( loaded );
    std::vector<std::pair<entt::entity, entt::entity>> moved;
    for( std::size_t i = 0; i < saved.size(); ++i )
    {
        moved.emplace_back( saved[ i ], loaded->entities[ i ] );
    }
    history.set_recording( true );
    history.remap( moved );
    history.update( false );
    CHECK( history.size() == 1 );

    const entt::entity restored = named( "箱" );
    CHECK( ( history.undo() == restored ) );
    CHECK( registry.get<scene::transform>( restored ).position.x == doctest::Approx( 0.0f ) );
}

TEST_CASE_FIXTURE( undo_fixture, "undo_history: プレハブのインスタンスを消して戻すと、つながりごと作り直し、パーツの値の変更も戻せる" )
{
    test::prefab_library prefabs;
    const guid lamp{ 9, 1 };
    prefabs.add( lamp, "lamp.nscene", R"({ "format": "ne.scene", "version": 1, "entities": [
        { "id": 1, "components": { "name": { "value": "ランプ" }, "transform": {} } },
        { "id": 2, "parent": 1, "components": { "name": { "value": "電球" }, "transform": {}, "point_light": { "range": 5 } } } ] })" );
    prefabs.open( components );
    const entt::entity root = scene::place_prefab( registry, prefabs.load( lamp ) );
    registry.emplace<scene::entity_name>( root, "lamp" );
    prefabs.build( registry, components );
    editor::undo_history history( registry, components );

    const entt::entity bulb = scene::find_prefab_part( registry, root, std::vector<u64>{ 2 } );
    REQUIRE( ( bulb != entt::null ) );
    registry.patch<scene::point_light>( bulb, []( scene::point_light& l ) { l.range = 9.0f; } );
    history.update( false );
    REQUIRE( history.next_undo() );
    CHECK( history.next_undo()->kind == undo_kind::component );
    history.undo();
    CHECK( registry.get<scene::point_light>( bulb ).range == 5.0f );
    history.redo();
    CHECK( registry.get<scene::point_light>( bulb ).range == 9.0f );

    scene::destroy_recursive( registry, root );
    history.update( false );   // ウィジェットの破棄は数えない
    REQUIRE( history.next_undo() );
    CHECK( history.next_undo()->kind == undo_kind::destroy );
    history.undo();
    const entt::entity again = scene::find_by_name( registry, "lamp" );
    REQUIRE( ( again != entt::null ) );
    REQUIRE( registry.all_of<scene::prefab_instance>( again ) );
    prefabs.build( registry, components );
    history.update( false );   // ウィジェットの作成も数えない
    CHECK( history.size() == 2 );
    const entt::entity rebuilt = scene::find_prefab_part( registry, again, std::vector<u64>{ 2 } );
    REQUIRE( ( rebuilt != entt::null ) );
    CHECK( registry.get<scene::point_light>( rebuilt ).range == 9.0f );   // ウィジェットの差分ごと作り直した
    registry.clear();
}

namespace
{
    std::vector<std::string> child_names( const entt::registry& registry, entt::entity parent )
    {
        std::vector<std::string> out;
        scene::for_each_child( registry, parent, [ & ]( entt::entity c ) { out.push_back( registry.get<scene::entity_name>( c ).value ); } );
        return out;
    }
}

TEST_CASE_FIXTURE( undo_fixture, "undo_history: 並べ替えを戻す。消したもの・付け替えたものは元の位置に戻る" )
{
    const entt::entity parent = make( "親" );
    const entt::entity a = make( "A", parent );
    const entt::entity b = make( "B", parent );
    const entt::entity c = make( "C", parent );
    editor::undo_history history( registry, components );

    // 並べ替え: C を先頭へ
    REQUIRE( scene::set_parent( registry, c, parent, true, a ) );
    history.update( false );
    REQUIRE( history.next_undo() );
    CHECK( history.next_undo()->kind == undo_kind::reorder );
    CHECK( ( child_names( registry, parent ) == std::vector<std::string>{ "C", "A", "B" } ) );
    CHECK( ( history.undo() == c ) );
    CHECK( ( child_names( registry, parent ) == std::vector<std::string>{ "A", "B", "C" } ) );
    history.redo();
    CHECK( ( child_names( registry, parent ) == std::vector<std::string>{ "C", "A", "B" } ) );
    history.undo();

    // 真ん中を消して戻すと、真ん中に戻る
    scene::destroy_recursive( registry, b );
    history.update( false );
    CHECK( ( child_names( registry, parent ) == std::vector<std::string>{ "A", "C" } ) );
    history.undo();
    CHECK( ( child_names( registry, parent ) == std::vector<std::string>{ "A", "B", "C" } ) );

    // 付け替え(ルートへ)を戻すと、元の位置に戻る
    const entt::entity a_now = named( "A" );
    scene::detach( registry, a_now );
    history.update( false );
    CHECK( history.next_undo()->kind == undo_kind::reparent );
    history.undo();
    CHECK( ( child_names( registry, parent ) == std::vector<std::string>{ "A", "B", "C" } ) );

    // ほかの兄弟の値を変えても、位置は変えない(コピーの位置がずれていない)
    move( named( "B" ), 4.0f );
    history.update( false );
    CHECK( history.next_undo()->kind == undo_kind::transform );
    history.undo();
    CHECK( ( child_names( registry, parent ) == std::vector<std::string>{ "A", "B", "C" } ) );
}

TEST_CASE( "duplicate_name: 兄弟で使っていない一番小さい番号を付ける" )
{
    const std::vector<std::string> siblings{ "箱", "箱 (1)", "箱 (3)", "床", "箱(2)" };
    CHECK( editor::duplicate_name( "箱", siblings ) == "箱 (2)" );
    CHECK( editor::duplicate_name( "箱 (3)", siblings ) == "箱 (2)" );
    CHECK( editor::duplicate_name( "床", siblings ) == "床 (1)" );
    CHECK( editor::duplicate_name( "箱(2)", siblings ) == "箱(2) (1)" );
    CHECK( editor::duplicate_base_name( "A (12)" ) == "A" );
    CHECK( editor::duplicate_base_name( "A (x)" ) == "A (x)" );
    CHECK( editor::duplicate_base_name( "A ()" ) == "A ()" );
}

TEST_CASE_FIXTURE( undo_fixture, "duplicate_entity: 子ごと元の直後にコピー、中で指し合う値はコピーした先へ。1 回の元に戻すで消える" )
{
    const entt::entity parent = make( "親" );
    const entt::entity box = make( "箱", parent, glm::vec3( 1, 2, 3 ) );
    const entt::entity lid = make( "ふた", box, glm::vec3( 0, 1, 0 ) );
    make( "床", parent );
    registry.emplace<scene::point_light>( lid, scene::point_light{ .range = 7.0f } );
    editor::undo_history history( registry, components );

    const entt::entity copy = editor::duplicate_entity( registry, components, box );
    REQUIRE( ( copy != entt::null ) );
    CHECK( ( child_names( registry, parent ) == std::vector<std::string>{ "箱", "箱 (1)", "床" } ) );
    CHECK( registry.get<scene::transform>( copy ).position == glm::vec3( 1, 2, 3 ) );
    CHECK( ( child_names( registry, copy ) == std::vector<std::string>{ "ふた" } ) );
    const entt::entity copied_lid = registry.get<scene::hierarchy>( copy ).first_child();
    CHECK( ( copied_lid != lid ) );
    CHECK( registry.get<scene::point_light>( copied_lid ).range == 7.0f );
    CHECK( registry.get<scene::transform>( copied_lid ).position == glm::vec3( 0, 1, 0 ) );

    // もう一度: 番号は (2)
    const entt::entity second = editor::duplicate_entity( registry, components, box );
    CHECK( registry.get<scene::entity_name>( second ).value == "箱 (2)" );
    CHECK( ( child_names( registry, parent ) == std::vector<std::string>{ "箱", "箱 (2)", "箱 (1)", "床" } ) );

    history.update( false );
    REQUIRE( history.next_undo() );
    CHECK( history.next_undo()->kind == undo_kind::create );
    history.undo();   // 2 つとも 1 つの操作(同じフレーム)
    CHECK( ( child_names( registry, parent ) == std::vector<std::string>{ "箱", "床" } ) );
    CHECK_FALSE( registry.valid( copied_lid ) );
    history.redo();
    CHECK( ( child_names( registry, parent ) == std::vector<std::string>{ "箱", "箱 (2)", "箱 (1)", "床" } ) );
    CHECK( ( child_names( registry, named( "箱 (1)" ) ) == std::vector<std::string>{ "ふた" } ) );
}

TEST_CASE_FIXTURE( undo_fixture, "duplicate_entity: プレハブのインスタンスはつながりと差分を保ち、パーツは普通のエンティティとしてコピーする" )
{
    test::prefab_library prefabs;
    const guid lamp{ 9, 2 };
    prefabs.add( lamp, "lamp.nscene", R"({ "format": "ne.scene", "version": 1, "entities": [
        { "id": 1, "components": { "name": { "value": "ランプ" }, "transform": {} } },
        { "id": 2, "parent": 1, "components": { "name": { "value": "電球" }, "transform": {}, "point_light": { "range": 5 } } } ] })" );
    prefabs.open( components );
    const entt::entity root = scene::place_prefab( registry, prefabs.load( lamp ) );
    prefabs.build( registry, components );
    const entt::entity bulb = scene::find_prefab_part( registry, root, std::vector<u64>{ 2 } );
    REQUIRE( ( bulb != entt::null ) );
    registry.patch<scene::point_light>( bulb, []( scene::point_light& l ) { l.range = 9.0f; } );

    const entt::entity copy = editor::duplicate_entity( registry, components, root );
    REQUIRE( registry.all_of<scene::prefab_instance>( copy ) );
    CHECK( ( scene::child_at( registry, copy, 0 ) == entt::null ) );   // ウィジェットはコピーしない(作り直す)
    prefabs.build( registry, components );
    const entt::entity copied_bulb = scene::find_prefab_part( registry, copy, std::vector<u64>{ 2 } );
    REQUIRE( ( copied_bulb != entt::null ) );
    CHECK( registry.get<scene::point_light>( copied_bulb ).range == 9.0f );

    const entt::entity part_copy = editor::duplicate_entity( registry, components, bulb );
    CHECK_FALSE( registry.all_of<scene::prefab_part>( part_copy ) );
    CHECK( registry.get<scene::point_light>( part_copy ).range == 9.0f );
    CHECK( ( scene::parent_of( registry, part_copy ) == scene::parent_of( registry, bulb ) ) );   // 元の直後
    CHECK( ( registry.get<scene::hierarchy>( bulb ).next() == part_copy ) );
    CHECK( registry.get<scene::entity_name>( part_copy ).value == "電球 (1)" );
    registry.clear();
}

TEST_CASE_FIXTURE( undo_fixture, "undo_history: ルートの並べ替えと、消したルートを元の位置に戻す" )
{
    make( "A" );
    make( "B" );
    make( "C" );
    editor::undo_history history( registry, components );
    const auto names = [ & ] {
        std::vector<std::string> out;
        for( const entt::entity e : scene::roots( registry ) )
        {
            out.push_back( registry.get<scene::entity_name>( e ).value );
        }
        return out;
    };
    REQUIRE( scene::move_to_index( registry, named( "C" ), 0 ) );
    history.update( false );
    REQUIRE( history.next_undo() );
    CHECK( history.next_undo()->kind == undo_kind::reorder );
    history.undo();
    CHECK( ( names() == std::vector<std::string>{ "A", "B", "C" } ) );
    history.redo();
    CHECK( ( names() == std::vector<std::string>{ "C", "A", "B" } ) );

    scene::destroy_recursive( registry, named( "A" ) );
    history.update( false );
    history.undo();
    CHECK( ( names() == std::vector<std::string>{ "C", "A", "B" } ) );

    const entt::entity copy = editor::duplicate_entity( registry, components, named( "C" ) );
    CHECK( registry.get<scene::entity_name>( copy ).value == "C (1)" );
    CHECK( ( names() == std::vector<std::string>{ "C", "C (1)", "A", "B" } ) );
    history.update( false );
    history.undo();
    CHECK( ( names() == std::vector<std::string>{ "C", "A", "B" } ) );
}

TEST_CASE_FIXTURE( undo_fixture, "undo_history: いくつかまとめた変更(移動・削除)は 1 回で戻る" )
{
    const entt::entity a = make( "A" );
    const entt::entity b = make( "B", entt::null, glm::vec3( 2, 0, 0 ) );
    editor::undo_history history( registry, components );
    for( float x : { 1.0f, 2.0f } )
    {
        move( a, x );
        move( b, 2.0f + x );
        history.update( true );
    }
    history.update( false );
    REQUIRE( history.size() == 1 );
    CHECK( history.next_undo()->kind == undo_kind::transform );
    history.undo();
    CHECK( registry.get<scene::transform>( a ).position.x == 0.0f );
    CHECK( registry.get<scene::transform>( b ).position.x == 2.0f );

    scene::destroy_recursive( registry, a );
    scene::destroy_recursive( registry, b );
    history.update( false );
    history.undo();
    CHECK( ( named( "A" ) != entt::null ) );
    CHECK( ( named( "B" ) != entt::null ) );
}

TEST_CASE_FIXTURE( undo_fixture, "コピーと貼り付け: プレハブはつながりと差分ごと写り、貼ったものは 1 回の元に戻すで消える" )
{
    test::prefab_library prefabs;
    const guid lamp{ 9, 3 };
    prefabs.add( lamp, "lamp.nscene", R"({ "format": "ne.scene", "version": 1, "entities": [
        { "id": 1, "components": { "name": { "value": "ランプ" }, "transform": {} } },
        { "id": 2, "parent": 1, "components": { "name": { "value": "電球" }, "transform": {}, "point_light": { "range": 5 } } } ] })" );
    prefabs.open( components );
    const entt::entity root = scene::place_prefab( registry, prefabs.load( lamp ) );
    registry.emplace<scene::entity_name>( root, "lamp" );
    prefabs.build( registry, components );
    const entt::entity bulb = scene::find_prefab_part( registry, root, std::vector<u64>{ 2 } );
    REQUIRE( ( bulb != entt::null ) );
    registry.patch<scene::point_light>( bulb, []( scene::point_light& l ) { l.range = 9.0f; } );
    editor::undo_history history( registry, components );

    const std::array<entt::entity, 1> roots{ root };
    const std::string content = scene::save_entities( registry, components, roots );
    CHECK( content.find( "電球" ) == std::string::npos );   // ウィジェットは書かない(差分だけ)
    auto pasted = scene::load_scene( content, registry, components );
    REQUIRE( pasted );
    REQUIRE( pasted->entities.size() == 1 );
    prefabs.build( registry, components );
    const entt::entity copied_bulb = scene::find_prefab_part( registry, pasted->entities[ 0 ], std::vector<u64>{ 2 } );
    REQUIRE( ( copied_bulb != entt::null ) );
    CHECK( registry.get<scene::point_light>( copied_bulb ).range == 9.0f );

    history.update( false );
    REQUIRE( history.next_undo() );
    CHECK( history.next_undo()->kind == undo_kind::create );
    history.undo();
    CHECK_FALSE( registry.valid( pasted->entities[ 0 ] ) );
    CHECK( registry.valid( root ) );

    // ウィジェットだけをコピーすると普通のエンティティ
    const std::array<entt::entity, 1> part{ bulb };
    auto plain = scene::load_scene( scene::save_entities( registry, components, part ), registry, components );
    REQUIRE( plain );
    REQUIRE( plain->entities.size() == 1 );
    CHECK_FALSE( registry.all_of<scene::prefab_part>( plain->entities[ 0 ] ) );
    CHECK( registry.get<scene::point_light>( plain->entities[ 0 ] ).range == 9.0f );
    registry.clear();
}
