// プレハブのインスタンス: 置く、パーツを作る、差分の保存と読み直し、プレハブの変更が上書きしていない項目に効くこと、
// 入れ子のプレハブ、パーツの削除とパーツの下に足したエンティティ、戻す・つながりを切る

#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"
#include "ne/scene/prefab.h"
#include "support/prefab_library.h"

#include <doctest/doctest.h>

#include <format>
#include <initializer_list>
#include <string>

using namespace ne;

namespace
{
    const guid lamp_id{ 9, 1 };
    const guid pair_id{ 9, 2 };

    // ルート「ランプ」と子「電球」(点光源)。version でプレハブの中身を変える
    std::string lamp_text( float intensity, std::string_view bulb_name )
    {
        return std::format( R"({{ "format": "ne.scene", "version": 1, "entities": [
            {{ "id": 10, "components": {{ "name": {{ "value": "ランプ" }}, "transform": {{}}, "mesh_renderer": {{}} }} }},
            {{ "id": 20, "parent": 10, "components": {{ "name": {{ "value": "{}" }}, "transform": {{ "position": [ 0, 2, 0 ] }},
                "point_light": {{ "intensity": {}, "range": 5 }} }} }} ] }})",
                            bulb_name, intensity );
    }

    // ランプを2つ入れたプレハブ(入れ子)。左のランプは電球の強さを 50 に上書きしている
    std::string pair_text()
    {
        return std::format( R"({{ "format": "ne.scene", "version": 1, "entities": [
            {{ "id": 1, "components": {{ "name": {{ "value": "ペア" }}, "transform": {{}} }} }},
            {{ "id": 2, "parent": 1, "prefab": {{ "source": "{0}",
                "overrides": [ {{ "part": 20, "component": "point_light", "field": "intensity", "value": 50 }} ] }},
              "components": {{ "name": {{ "value": "左" }}, "transform": {{ "position": [ -1, 0, 0 ] }} }} }},
            {{ "id": 3, "parent": 1, "prefab": {{ "source": "{0}" }},
              "components": {{ "name": {{ "value": "右" }}, "transform": {{ "position": [ 1, 0, 0 ] }} }} }} ] }})",
                            lamp_id.to_string() );
    }

    // プレハブ(ランプとペア)を入れたアセットの置き場と、それを読む component_registry
    struct prefab_world
    {
        explicit prefab_world( float intensity = 100.0f, std::string_view bulb_name = "電球" )
        {
            prefabs.add( lamp_id, "lamp.nscene", lamp_text( intensity, bulb_name ) );
            prefabs.add( pair_id, "pair.nscene", pair_text() );
            scene::register_components( components );
            prefabs.open( components );
        }
        ~prefab_world() { registry.clear(); }   // 参照(prefab_instance::source)を置き場より先に捨てる

        // 読み終わるまで待って、全部のパーツを作る(入れ子も)
        void build() { prefabs.build( registry, components ); }

        entt::entity find( entt::entity instance, std::initializer_list<u64> path )
        {
            return scene::find_prefab_part( registry, instance, std::vector<u64>( path ) );
        }

        // パーツでないルート(保存されるもの)の中で最初のもの
        entt::entity outer_root()
        {
            for( const auto [ e, instance ] : registry.view<scene::prefab_instance>().each() )
            {
                if( !registry.all_of<scene::prefab_part>( e ) )
                {
                    return e;
                }
            }
            return entt::null;
        }

        entt::entity part( entt::entity instance, u64 id )
        {
            for( const auto [ e, p ] : registry.view<scene::prefab_part>().each() )
            {
                if( p.instance() == instance && p.id() == id )
                {
                    return e;
                }
            }
            return entt::null;
        }

        entt::entity instance_root()
        {
            const auto view = registry.view<scene::prefab_instance>();
            return view.empty() ? entt::null : view.front();
        }

        test::prefab_library prefabs;
        scene::component_registry components;
        entt::registry registry;
    };

    std::size_t count_of( const std::string& text, std::string_view word )
    {
        std::size_t count = 0;
        for( std::size_t at = text.find( word ); at != std::string::npos; at = text.find( word, at + 1 ) )
        {
            ++count;
        }
        return count;
    }
}

TEST_CASE( "プレハブ: 置いたルートの子にパーツを作り、保存ではパーツを書かずに差分だけを書く" )
{
    prefab_world world;
    const entt::entity root = scene::place_prefab( world.registry, world.prefabs.load( lamp_id ) );
    world.registry.get<scene::transform>( root ).position = glm::vec3( 3.0f, 0.0f, 8.0f );
    world.build();

    const entt::entity lamp = world.part( root, 10 );
    const entt::entity bulb = world.part( root, 20 );
    REQUIRE( ( lamp != entt::null ) );
    REQUIRE( ( bulb != entt::null ) );
    CHECK( scene::parent_of( world.registry, lamp ) == root );
    CHECK( scene::parent_of( world.registry, bulb ) == lamp );
    CHECK( world.registry.get<scene::point_light>( bulb ).intensity == 100.0f );

    // 差分が無ければ何も書かない
    CHECK( scene::prefab_overrides( world.registry, world.components, root ).empty() );

    // 項目を変える・コンポーネントを外す・足す
    world.registry.get<scene::point_light>( bulb ).range = 9.0f;
    world.registry.remove<scene::mesh_renderer>( lamp );
    world.registry.emplace<scene::spot_light>( bulb, scene::spot_light{ .intensity = 7.0f } );
    const std::vector<scene::prefab_override> overrides = scene::prefab_overrides( world.registry, world.components, root );
    REQUIRE( overrides.size() == 3 );

    const std::string text = scene::save_scene( world.registry, world.components );
    INFO( text );
    CHECK( count_of( text, "\"id\":" ) == 1 );   // ルートだけ(パーツは書かない)
    CHECK( text.find( "\"source\": \"" + lamp_id.to_string() + "\"" ) != std::string::npos );
    CHECK( text.find( R"("component": "point_light", "field": "range", "value": 9)" ) != std::string::npos );
    CHECK( text.find( R"("component": "mesh_renderer", "remove": true)" ) != std::string::npos );
    CHECK( text.find( "\"電球\"" ) == std::string::npos );   // パーツの名前は書かない

    // 読み直す: ルートだけを作り、プレハブを読み終えたらパーツを作って差分を当てる
    world.registry.clear();
    auto loaded = scene::load_scene( text, world.registry, world.components );
    REQUIRE_MESSAGE( loaded, ( loaded ? std::string() : loaded.error().message ) );
    REQUIRE( loaded->entities.size() == 1 );
    const entt::entity again = loaded->entities[ 0 ];
    CHECK( world.registry.get<scene::transform>( again ).position == glm::vec3( 3.0f, 0.0f, 8.0f ) );
    world.build();
    const entt::entity bulb2 = world.part( again, 20 );
    REQUIRE( ( bulb2 != entt::null ) );
    CHECK( world.registry.get<scene::point_light>( bulb2 ).range == 9.0f );
    CHECK( world.registry.get<scene::point_light>( bulb2 ).intensity == 100.0f );
    REQUIRE( world.registry.all_of<scene::spot_light>( bulb2 ) );
    CHECK( world.registry.get<scene::spot_light>( bulb2 ).intensity == 7.0f );
    CHECK_FALSE( world.registry.all_of<scene::mesh_renderer>( world.part( again, 10 ) ) );
    CHECK( scene::prefab_overrides( world.registry, world.components, again ).size() == 3 );
}

TEST_CASE( "プレハブ: プレハブを直すと、上書きしていない項目だけが新しい値になる" )
{
    std::string saved;
    {
        prefab_world v1( 100.0f, "電球" );
        const entt::entity root = scene::place_prefab( v1.registry, v1.prefabs.load( lamp_id ) );
        v1.build();
        v1.registry.get<scene::point_light>( v1.part( root, 20 ) ).range = 9.0f;   // 上書き
        saved = scene::save_scene( v1.registry, v1.components );
    }
    prefab_world v2( 250.0f, "LED" );   // 同じ GUID のプレハブを直した
    REQUIRE( scene::load_scene( saved, v2.registry, v2.components ) );
    v2.build();
    const entt::entity bulb = v2.part( v2.instance_root(), 20 );
    REQUIRE( ( bulb != entt::null ) );
    CHECK( v2.registry.get<scene::point_light>( bulb ).intensity == 250.0f );   // プレハブの新しい値
    CHECK( v2.registry.get<scene::point_light>( bulb ).range == 9.0f );          // 上書きは残る
    CHECK( v2.registry.get<scene::entity_name>( bulb ).value == "LED" );
}

TEST_CASE( "プレハブ: パーツを作り直しても差分は残る。読めないプレハブの差分も保存し直せる" )
{
    prefab_world world;
    const entt::entity root = scene::place_prefab( world.registry, world.prefabs.load( lamp_id ) );
    world.build();
    world.registry.get<scene::point_light>( world.part( root, 20 ) ).range = 9.0f;

    scene::rebuild_prefab_instance( world.registry, world.components, root );
    CHECK( ( world.part( root, 20 ) == entt::null ) );   // パーツは消えた
    CHECK( world.registry.get<scene::prefab_instance>( root ).overrides.size() == 1 );
    world.build();
    CHECK( world.registry.get<scene::point_light>( world.part( root, 20 ) ).range == 9.0f );

    // 置き場に無いプレハブ: パーツは作らず、差分はそのまま保存する
    const std::string text = std::format( R"({{ "format": "ne.scene", "version": 1, "entities": [
        {{ "id": 0, "prefab": {{ "source": "{}",
          "overrides": [ {{ "part": 20, "component": "point_light", "field": "range", "value": 4 }} ] }},
          "components": {{ "transform": {{}} }} }} ] }})",
                                          guid{ 9, 99 }.to_string() );
    entt::registry other;
    REQUIRE( scene::load_scene( text, other, world.components ) );
    CHECK( scene::build_prefab_instances( other, world.components ) == 0 );
    const std::string saved = scene::save_scene( other, world.components );
    CHECK( saved.find( R"("field": "range", "value": 4)" ) != std::string::npos );
    other.clear();
}

TEST_CASE( "シーン: 読んだ id を覚えて、保存し直しても同じ id で書く(重なる id には新しい番号)" )
{
    scene::component_registry components;
    scene::register_components( components );
    entt::registry registry;
    const std::string text = R"({ "format": "ne.scene", "version": 1, "entities": [
        { "id": 10, "components": { "transform": {} } },
        { "id": 20, "parent": 10, "components": { "transform": {} } } ] })";
    REQUIRE( scene::load_scene( text, registry, components ) );
    REQUIRE( scene::load_scene( text, registry, components ) );   // 同じ id をもう1組
    const entt::entity added = registry.create();
    registry.emplace<scene::transform>( added );

    const std::string saved = scene::save_scene( registry, components );
    INFO( saved );
    CHECK( saved.find( "\"id\": 10" ) != std::string::npos );
    CHECK( saved.find( "\"id\": 20" ) != std::string::npos );
    CHECK( saved.find( "\"parent\": 10" ) != std::string::npos );
    CHECK( count_of( saved, "\"id\":" ) == 5 );
    auto reloaded = scene::scene_document::parse( saved );   // id は重ならない
    CHECK( reloaded );
}

TEST_CASE( "プレハブ: 入れ子のプレハブのパーツを [外, 中] で上書きし、外の上書きが中のプレハブの上書きに勝つ" )
{
    prefab_world world;
    const entt::entity root = scene::place_prefab( world.registry, world.prefabs.load( pair_id ) );
    world.build();

    const entt::entity left = world.find( root, { 2, 20 } );
    const entt::entity right = world.find( root, { 3, 20 } );
    REQUIRE( ( left != entt::null ) );
    REQUIRE( ( right != entt::null ) );
    CHECK( world.registry.get<scene::point_light>( left ).intensity == 50.0f );    // ペアのファイルの上書き
    CHECK( world.registry.get<scene::point_light>( right ).intensity == 100.0f );  // ランプの値
    CHECK( scene::prefab_overrides( world.registry, world.components, root ).empty() );
    const auto location = scene::locate_prefab_part( world.registry, left );
    REQUIRE( location );
    CHECK( location->instance == root );
    CHECK( location->part == scene::prefab_path{ 2, 20 } );

    world.registry.get<scene::point_light>( left ).range = 9.0f;
    world.registry.get<scene::point_light>( left ).intensity = 80.0f;   // 中のプレハブが上書きした項目を、外でさらに上書き
    world.registry.get<scene::point_light>( right ).intensity = 70.0f;
    CHECK( scene::prefab_overrides( world.registry, world.components, root ).size() == 3 );

    const std::string text = scene::save_scene( world.registry, world.components );
    INFO( text );
    CHECK( count_of( text, "\"id\":" ) == 1 );
    CHECK( text.find( R"("part": [ 2, 20 ], "component": "point_light", "field": "range", "value": 9)" ) != std::string::npos );
    CHECK( text.find( R"("part": [ 2, 20 ], "component": "point_light", "field": "intensity", "value": 80)" ) != std::string::npos );
    CHECK( text.find( R"("part": [ 3, 20 ], "component": "point_light", "field": "intensity", "value": 70)" ) != std::string::npos );

    world.registry.clear();
    REQUIRE( scene::load_scene( text, world.registry, world.components ) );
    world.build();
    const entt::entity again = world.outer_root();
    const entt::entity left2 = world.find( again, { 2, 20 } );
    const entt::entity right2 = world.find( again, { 3, 20 } );
    REQUIRE( ( left2 != entt::null ) );
    REQUIRE( ( right2 != entt::null ) );
    CHECK( world.registry.get<scene::point_light>( left2 ).range == 9.0f );
    CHECK( world.registry.get<scene::point_light>( left2 ).intensity == 80.0f );
    CHECK( world.registry.get<scene::point_light>( right2 ).intensity == 70.0f );
    CHECK( world.registry.get<scene::point_light>( right2 ).range == 5.0f );
    CHECK( scene::prefab_overrides( world.registry, world.components, again ).size() == 3 );
}

TEST_CASE( "プレハブ: 消したパーツと、パーツの下に足したエンティティを保存し、読み直しと作り直しでパーツの下に戻す" )
{
    prefab_world world;
    const entt::entity root = scene::place_prefab( world.registry, world.prefabs.load( lamp_id ) );
    world.build();
    const entt::entity lamp = world.part( root, 10 );
    scene::destroy_recursive( world.registry, world.part( root, 20 ) );

    const entt::entity added = world.registry.create();
    world.registry.emplace<scene::entity_name>( added, "追加" );
    world.registry.emplace<scene::transform>( added, scene::transform{ .position = glm::vec3( 0.0f, 5.0f, 0.0f ) } );
    REQUIRE( scene::set_parent( world.registry, added, lamp, false ) );

    const std::vector<scene::prefab_override> overrides = scene::prefab_overrides( world.registry, world.components, root );
    REQUIRE( overrides.size() == 1 );
    CHECK( overrides[ 0 ].change == scene::prefab_change::remove_part );
    CHECK( overrides[ 0 ].part == scene::prefab_path{ 20 } );

    // 作り直しても、足したエンティティは新しいパーツの子に戻る
    scene::rebuild_prefab_instance( world.registry, world.components, root );
    CHECK( world.registry.all_of<scene::prefab_attachment>( added ) );
    world.build();
    CHECK_FALSE( world.registry.all_of<scene::prefab_attachment>( added ) );
    CHECK( scene::parent_of( world.registry, added ) == world.part( root, 10 ) );
    CHECK( ( world.part( root, 20 ) == entt::null ) );
    CHECK( world.registry.get<scene::transform>( added ).position == glm::vec3( 0.0f, 5.0f, 0.0f ) );

    const std::string text = scene::save_scene( world.registry, world.components );
    INFO( text );
    CHECK( text.find( R"({ "part": 20, "remove": "entity" })" ) != std::string::npos );
    CHECK( text.find( "\"parent_part\": 10" ) != std::string::npos );
    CHECK( text.find( "\"追加\"" ) != std::string::npos );

    world.registry.clear();
    auto loaded = scene::load_scene( text, world.registry, world.components );
    REQUIRE_MESSAGE( loaded, ( loaded ? std::string() : loaded.error().message ) );
    REQUIRE( loaded->entities.size() == 2 );
    world.build();
    const entt::entity again = world.outer_root();
    entt::entity added2 = entt::null;
    for( const auto [ e, name ] : world.registry.view<scene::entity_name>().each() )
    {
        if( name.value == "追加" )
        {
            added2 = e;
        }
    }
    REQUIRE( ( added2 != entt::null ) );
    CHECK( scene::parent_of( world.registry, added2 ) == world.part( again, 10 ) );
    CHECK( ( world.part( again, 20 ) == entt::null ) );
    CHECK( scene::save_scene( world.registry, world.components ) == text );   // 保存し直しても同じ
}

TEST_CASE( "プレハブ: 項目・コンポーネントを1つずつ戻す、全部戻す、つながりを切る" )
{
    prefab_world world;
    const entt::entity root = scene::place_prefab( world.registry, world.prefabs.load( lamp_id ) );
    world.build();
    const entt::entity lamp = world.part( root, 10 );
    const entt::entity bulb = world.part( root, 20 );
    world.registry.get<scene::point_light>( bulb ).range = 9.0f;
    world.registry.get<scene::point_light>( bulb ).intensity = 3.0f;
    world.registry.remove<scene::mesh_renderer>( lamp );
    world.registry.emplace<scene::spot_light>( bulb );
    REQUIRE( scene::prefab_overrides( world.registry, world.components, root ).size() == 4 );

    CHECK( scene::revert_prefab_override( world.registry, world.components, bulb, "point_light", "range" ) );
    CHECK( world.registry.get<scene::point_light>( bulb ).range == 5.0f );
    CHECK( world.registry.get<scene::point_light>( bulb ).intensity == 3.0f );   // 他の項目はそのまま
    CHECK_FALSE( scene::revert_prefab_override( world.registry, world.components, bulb, "point_light", "range" ) );   // もう戻っている
    CHECK( scene::revert_prefab_override( world.registry, world.components, lamp, "mesh_renderer" ) );   // 外したものを付け直す
    CHECK( world.registry.all_of<scene::mesh_renderer>( lamp ) );
    CHECK( scene::revert_prefab_override( world.registry, world.components, bulb, "spot_light" ) );   // 足したものを外す
    CHECK_FALSE( world.registry.all_of<scene::spot_light>( bulb ) );
    CHECK( scene::prefab_overrides( world.registry, world.components, root ).size() == 1 );

    scene::revert_prefab_instance( world.registry, world.components, root );
    world.build();
    CHECK( world.registry.get<scene::point_light>( world.part( root, 20 ) ).intensity == 100.0f );
    CHECK( scene::prefab_overrides( world.registry, world.components, root ).empty() );

    // つながりを切ると、パーツは普通のエンティティとして保存する
    world.registry.get<scene::point_light>( world.part( root, 20 ) ).range = 7.0f;
    REQUIRE( scene::unpack_prefab_instance( world.registry, root ) );
    const auto parts = world.registry.view<scene::prefab_part>();   // in-place delete の置き場の view は empty() を持たない
    CHECK( parts.begin() == parts.end() );
    const std::string text = scene::save_scene( world.registry, world.components );
    INFO( text );
    CHECK( count_of( text, "\"id\":" ) == 3 );
    CHECK( text.find( "\"prefab\"" ) == std::string::npos );
    CHECK( text.find( "\"range\": 7" ) != std::string::npos );
}

TEST_CASE( "プレハブ: 入れ子の外のつながりを切ると、中のプレハブは中のプレハブとの差分を持つインスタンスになる" )
{
    prefab_world world;
    const entt::entity root = scene::place_prefab( world.registry, world.prefabs.load( pair_id ) );
    world.build();
    CHECK_FALSE( scene::unpack_prefab_instance( world.registry, world.find( root, { 2 } ) ) );   // 中のルートは外のパーツ
    REQUIRE( scene::unpack_prefab_instance( world.registry, root ) );

    const std::string text = scene::save_scene( world.registry, world.components );
    INFO( text );
    CHECK( count_of( text, "\"prefab\"" ) == 2 );   // 左右のランプ
    CHECK( text.find( R"({ "part": 20, "component": "point_light", "field": "intensity", "value": 50 })" ) != std::string::npos );
    CHECK( text.find( "\"ペア\"" ) != std::string::npos );
}

TEST_CASE( "プレハブ: prefab_baseline_cache で比べる元を使い回しても、インスタンスごとの差分は同じ" )
{
    prefab_world world;
    const entt::entity a = scene::place_prefab( world.registry, world.prefabs.load( lamp_id ) );
    const entt::entity b = scene::place_prefab( world.registry, world.prefabs.load( lamp_id ) );
    world.build();
    world.registry.get<scene::point_light>( world.part( a, 20 ) ).range = 9.0f;
    world.registry.get<scene::point_light>( world.part( b, 20 ) ).intensity = 3.0f;

    scene::prefab_baseline_cache cache;
    for( const entt::entity root : { a, b, a } )
    {
        const auto plain = scene::prefab_overrides( world.registry, world.components, root );
        const auto cached = scene::prefab_overrides( world.registry, world.components, root, &cache );
        REQUIRE( plain.size() == 1 );
        REQUIRE( cached.size() == 1 );
        CHECK( cached[ 0 ].field == plain[ 0 ].field );
        CHECK( cached[ 0 ].value == plain[ 0 ].value );
    }
    // 保存も同じ(save_scene は中で cache を使う)
    const std::string text = scene::save_scene( world.registry, world.components );
    CHECK( text.find( R"("field": "range", "value": 9)" ) != std::string::npos );
    CHECK( text.find( R"("field": "intensity", "value": 3)" ) != std::string::npos );
}
