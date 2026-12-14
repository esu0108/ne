// シーンのファイル: 型の情報(reflect)、保存と読み込みの往復、親子とエンティティの参照の付け替え、警告とエラー、アセットの参照

#include "ne/anim/components.h"
#include "ne/audio/components.h"
#include "ne/job/job.h"
#include "ne/render/gpu_mesh.h"
#include "ne/scene/camera.h"
#include "ne/scene/component_changes.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/hierarchy.h"
#include "ne/scene/scene_file.h"
#include "support/read_file.h"
#include "support/test_assets.h"

#include <doctest/doctest.h>

#include <array>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <format>
#include <memory>
#include <string>
#include <thread>

using namespace ne;

namespace
{
    // アセットの代わり(読み込みはせず、GUID ごとの参照だけを作る)
    struct note
    {
        int value = 0;
    };

    class note_assets final : public asset::asset_storage<note>
    {
    public:
        asset::asset<note> load( const guid& asset_id )
        {
            u32 index = find( asset_id );
            if( index == invalid_index )
            {
                index = allocate_slot( asset_id );
            }
            ++loads;
            return make_reference( index );
        }

        int loads = 0;
    };

    enum class color : i8
    {
        red = -1,
        green = 0,
        blue = 7,
    };

    struct inner
    {
        float a = 1.0f;
        std::string label = "x";
    };

    struct circle
    {
        float radius = 1.0f;
    };

    struct square
    {
        glm::vec2 size = glm::vec2( 1.0f );
    };

    // 扱える型をすべて持つコンポーネント
    struct everything
    {
        bool flag = false;
        i32 count = 0;
        u8 small = 0;
        i64 big = 0;
        u64 huge = 0;
        float ratio = 0.0f;
        double precise = 0.0;
        std::string text;
        glm::vec2 v2 = glm::vec2( 0.0f );
        glm::vec3 v3 = glm::vec3( 0.0f );
        glm::vec4 v4 = glm::vec4( 0.0f );
        glm::quat rotation = glm::quat( 1.0f, 0.0f, 0.0f, 0.0f );
        guid id;
        color tint = color::green;
        inner nested;
        std::optional<float> maybe;
        std::vector<inner> list;
        std::vector<std::optional<float>> weights;
        std::variant<circle, square> shape;
        entt::entity target = entt::null;
        asset::asset<note> resource;
    };

    struct scene_fixture
    {
        scene_fixture()
        {
            scene::register_components( components );
            reflect::type_registry& types = components.types();
            types.enumeration<color>( "color", { { "red", color::red }, { "green", color::green }, { "blue", color::blue } } );
            types.structure<inner>( "inner" ).field<&inner::a>( "a" ).field<&inner::label>( "label" );
            types.structure<circle>( "circle" ).field<&circle::radius>( "radius" );
            types.structure<square>( "square" ).field<&square::size>( "size" );
            components.component<everything>( "everything" )
                .field<&everything::flag>( "flag" )
                .field<&everything::count>( "count" )
                .field<&everything::small>( "small" )
                .field<&everything::big>( "big" )
                .field<&everything::huge>( "huge" )
                .field<&everything::ratio>( "ratio" )
                .field<&everything::precise>( "precise" )
                .field<&everything::text>( "text" )
                .field<&everything::v2>( "v2" )
                .field<&everything::v3>( "v3" )
                .field<&everything::v4>( "v4" )
                .field<&everything::rotation>( "rotation" )
                .field<&everything::id>( "id" )
                .field<&everything::tint>( "tint" )
                .field<&everything::nested>( "nested" )
                .field<&everything::maybe>( "maybe" )
                .field<&everything::list>( "list" )
                .field<&everything::weights>( "weights" )
                .field<&everything::shape>( "shape" )
                .field<&everything::target>( "target" )
                .field<&everything::resource>( "resource" );
            types.asset_loader<note>( [ this ]( const guid& id ) { return notes.load( id ); } );
        }

        // 保存して、別の registry に読む
        scene::loaded_scene round_trip( entt::registry& out )
        {
            const std::string text = scene::save_scene( registry, components );
            auto loaded = scene::load_scene( text, out, components );
            REQUIRE_MESSAGE( loaded, ( loaded ? std::string() : loaded.error().message ) );
            return std::move( loaded ).value();
        }

        result<scene::loaded_scene> load( std::string_view text ) { return scene::load_scene( text, registry, components ); }

        note_assets notes;   // 参照より後に壊す(先に宣言する)
        scene::component_registry components;
        entt::registry registry;
    };

    constexpr std::string_view header = R"("format": "ne.scene", "version": 1, )";

    std::string scene_text( std::string_view entities )
    {
        return std::string( "{ " ) + std::string( header ) + "\"entities\": [ " + std::string( entities ) + " ] }";
    }
}

TEST_CASE( "reflect: 組み込みの型とコンテナの情報を作り、構造体の項目を並べる" )
{
    reflect::type_registry types;
    CHECK( types.of<float>().kind == reflect::kind::floating );
    CHECK( types.of<u8>().name == "u8" );
    CHECK( types.of<i64>().kind == reflect::kind::signed_integer );
    CHECK( types.of<glm::vec3>().components == 3 );
    const reflect::type_info& list = types.of<std::vector<std::optional<float>>>();
    CHECK( list.kind == reflect::kind::array );
    CHECK( list.element->kind == reflect::kind::optional );
    CHECK( list.element->element == &types.of<float>() );
    CHECK( &types.of<std::vector<std::optional<float>>>() == &list );   // 2 回目は同じもの

    types.structure<inner>( "inner" ).field<&inner::a>( "a" ).field<&inner::label>( "label" );
    const reflect::type_info* found = types.find( "inner" );
    REQUIRE( found != nullptr );
    REQUIRE( found->fields.size() == 2 );
    inner value{ .a = 3.0f, .label = "y" };
    CHECK( reflect::read_floating( *found->fields[ 0 ].type, found->fields[ 0 ].in( &value ) ) == 3.0 );
    CHECK( *static_cast<const std::string*>( found->find_field( "label" )->in( &value ) ) == "y" );

    CHECK( reflect::fits( types.of<u8>(), i64( 255 ) ) );
    CHECK_FALSE( reflect::fits( types.of<u8>(), i64( 256 ) ) );
    CHECK_FALSE( reflect::fits( types.of<i8>(), i64( -129 ) ) );
    CHECK_FALSE( reflect::fits( types.of<u32>(), i64( -1 ) ) );
}

TEST_CASE( "reflect: 配列の要素を入れる・消す・入れ替える・コピーする。アセットの種類は読む関数を登録すると入る" )
{
    reflect::type_registry types;
    const reflect::type_info& list = types.of<std::vector<int>>();
    std::vector<int> v{ 1, 2, 3 };
    list.array_insert( &v, 1 );
    CHECK( v == std::vector<int>{ 1, 0, 2, 3 } );
    list.array_erase( &v, 0 );
    list.array_swap( &v, 0, 2 );
    CHECK( v == std::vector<int>{ 3, 2, 0 } );
    REQUIRE( list.array_duplicate != nullptr );
    list.array_duplicate( &v, 1 );
    CHECK( v == std::vector<int>{ 3, 2, 2, 0 } );

    CHECK( types.of<scene::scene_asset>().asset_type.empty() );
    types.asset_loader<scene::scene_document>( []( const guid& ) { return scene::scene_asset(); } );
    CHECK( types.of<scene::scene_asset>().asset_type == scene::scene_document::asset_type );
}

TEST_CASE_FIXTURE( scene_fixture, "シーン: すべての種類の値が保存して読み直すと同じになる" )
{
    const entt::entity other = registry.create();
    registry.emplace<scene::entity_name>( other, "的" );
    const entt::entity e = registry.create();
    everything& v = registry.emplace<everything>( e );
    v.flag = true;
    v.count = -42;
    v.small = 200;
    v.big = -( i64( 1 ) << 40 );
    v.huge = ~u64( 0 );
    v.ratio = 0.1f;
    v.precise = 1.0 / 3.0;
    v.text = "改行\nと \"引用\" と \\";
    v.v2 = glm::vec2( 1.5f, -2.0f );
    v.v3 = glm::vec3( 1e-7f, 3.25f, -0.0f );
    v.v4 = glm::vec4( 1, 2, 3, 4 );
    v.rotation = glm::normalize( glm::quat( 0.7f, 0.1f, 0.2f, 0.3f ) );
    v.id = guid{ 0x0123456789abcdefull, 0xfedcba9876543210ull };
    v.tint = color::red;
    v.nested = { .a = 2.5f, .label = "中" };
    v.maybe = 0.75f;
    v.list = { { .a = 1.0f, .label = "a" }, { .a = 2.0f, .label = "b" } };
    v.weights = { 0.5f, std::nullopt, 1.0f };
    v.shape = square{ glm::vec2( 2.0f, 3.0f ) };
    v.target = other;
    v.resource = notes.load( guid{ 1, 2 } );

    entt::registry out;
    const scene::loaded_scene loaded = round_trip( out );
    REQUIRE( loaded.entities.size() == 2 );
    CHECK( loaded.warnings.empty() );
    const auto with = [ & ]( auto&& pred ) { return *std::ranges::find_if( loaded.entities, pred ); };
    const entt::entity read_other = with( [ & ]( entt::entity x ) { return out.all_of<scene::entity_name>( x ); } );
    const entt::entity read = with( [ & ]( entt::entity x ) { return out.all_of<everything>( x ); } );
    const everything& r = out.get<everything>( read );
    CHECK( r.flag );
    CHECK( r.count == -42 );
    CHECK( r.small == 200 );
    CHECK( r.big == v.big );
    CHECK( r.huge == v.huge );
    CHECK( r.ratio == v.ratio );   // float は最短の表記で、ちょうど元に戻る
    CHECK( r.precise == v.precise );
    CHECK( r.text == v.text );
    CHECK( r.v2 == v.v2 );
    CHECK( r.v3 == v.v3 );
    CHECK( r.v4 == v.v4 );
    CHECK( r.rotation == v.rotation );
    CHECK( r.id == v.id );
    CHECK( r.tint == color::red );
    CHECK( r.nested.a == 2.5f );
    CHECK( r.nested.label == "中" );
    CHECK( r.maybe == 0.75f );
    REQUIRE( r.list.size() == 2 );
    CHECK( r.list[ 1 ].label == "b" );
    CHECK( r.weights == v.weights );
    REQUIRE( std::holds_alternative<square>( r.shape ) );
    CHECK( std::get<square>( r.shape ).size == glm::vec2( 2.0f, 3.0f ) );
    CHECK( r.target == read_other );   // 新しいエンティティに付け替える
    CHECK( out.get<scene::entity_name>( read_other ).value == "的" );
    CHECK( r.resource.id() == guid{ 1, 2 } );
    CHECK( notes.loads == 2 );   // 作ったときと読んだとき
}

TEST_CASE_FIXTURE( scene_fixture, "シーン: 書いた形(小さな配列は1行、variant は選択肢の名前、null)" )
{
    const entt::entity e = registry.create();
    registry.emplace<scene::transform>( e, scene::transform{ .position = glm::vec3( 1.0f, 2.0f, 3.0f ) } );
    everything& v = registry.emplace<everything>( e );
    v.weights = { 0.5f, std::nullopt };

    const std::string text = scene::save_scene( registry, components );
    CHECK( text.find( R"("format": "ne.scene")" ) != std::string::npos );
    CHECK( text.find( R"("position": [ 1, 2, 3 ])" ) != std::string::npos );
    CHECK( text.find( R"("rotation": [ 0, 0, 0, 1 ])" ) != std::string::npos );   // x, y, z, w
    CHECK( text.find( R"("weights": [ 0.5, null ])" ) != std::string::npos );
    CHECK( text.find( R"("circle": {)" ) != std::string::npos );
    CHECK( text.find( R"("tint": "green")" ) != std::string::npos );
    CHECK( text.find( R"("target": null)" ) != std::string::npos );
    CHECK( text.find( R"("resource": null)" ) != std::string::npos );
    CHECK( text.find( R"("list": [])" ) != std::string::npos );
    // 登録したコンポーネントを持たないエンティティは書かない
    (void)registry.create();
    CHECK( scene::save_scene( registry, components ) == text );
}

TEST_CASE_FIXTURE( scene_fixture, "シーン: 親子の並びを保ち、読み直すたびに別のエンティティになる" )
{
    const auto make = [ & ]( std::string name ) {
        const entt::entity e = registry.create();
        registry.emplace<scene::entity_name>( e, std::move( name ) );
        registry.emplace<scene::transform>( e );
        return e;
    };
    const entt::entity root = make( "ルート" );
    const entt::entity b = make( "b" );
    const entt::entity a = make( "a" );
    const entt::entity leaf = make( "葉" );
    scene::set_parent( registry, b, root );
    scene::set_parent( registry, a, root );   // 子の並びは b、a(作った順と違う)
    scene::set_parent( registry, leaf, a );
    registry.patch<scene::transform>( a, []( scene::transform& t ) { t.position = glm::vec3( 0.0f, 1.0f, 0.0f ); } );

    const std::string text = scene::save_scene( registry, components );
    entt::registry out;
    const auto first = scene::load_scene( text, out, components );
    const auto second = scene::load_scene( text, out, components );
    REQUIRE( first );
    REQUIRE( second );
    REQUIRE( first->entities.size() == 4 );
    // ファイルの順は親の後に子(子の並びの順)
    const auto name_of = [ & ]( entt::entity e ) { return out.get<scene::entity_name>( e ).value; };
    CHECK( name_of( first->entities[ 0 ] ) == "ルート" );
    CHECK( name_of( first->entities[ 1 ] ) == "b" );
    CHECK( name_of( first->entities[ 2 ] ) == "a" );
    CHECK( name_of( first->entities[ 3 ] ) == "葉" );
    CHECK( scene::parent_of( out, first->entities[ 3 ] ) == first->entities[ 2 ] );
    CHECK( scene::parent_of( out, first->entities[ 1 ] ) == first->entities[ 0 ] );
    CHECK( ( scene::parent_of( out, first->entities[ 0 ] ) == entt::null ) );
    std::vector<entt::entity> children;
    scene::for_each_child( out, first->entities[ 0 ], [ & ]( entt::entity c ) { children.push_back( c ); } );
    CHECK( children == std::vector{ first->entities[ 1 ], first->entities[ 2 ] } );
    // ローカルのトランスフォームのまま(親子をつないでも変わらない)
    CHECK( out.get<scene::transform>( first->entities[ 2 ] ).position == glm::vec3( 0.0f, 1.0f, 0.0f ) );
    // 2 回目は別のエンティティで、つながりも2回目の中で閉じている
    for( std::size_t i = 0; i < 4; ++i )
    {
        CHECK( first->entities[ i ] != second->entities[ i ] );
    }
    CHECK( scene::parent_of( out, second->entities[ 3 ] ) == second->entities[ 2 ] );
}

TEST_CASE_FIXTURE( scene_fixture, "シーン: parent を渡すと、ファイルのルートを parent の子にする" )
{
    const entt::entity holder = registry.create();
    registry.emplace<scene::transform>( holder );
    auto loaded = load( scene_text( R"({ "id": 5, "components": { "transform": { "position": [ 1, 0, 0 ] } } },
                                         { "id": 9, "parent": 5, "components": { "transform": {} } },
                                         { "id": 2, "components": { "name": { "value": "transform なし" } } })" ) );
    REQUIRE( loaded );
    const auto again = scene::load_scene( scene_text( R"({ "id": 0, "components": { "transform": {} } })" ), registry, components, holder );
    REQUIRE( again );
    CHECK( scene::parent_of( registry, again->entities[ 0 ] ) == holder );
    CHECK( scene::parent_of( registry, loaded->entities[ 1 ] ) == loaded->entities[ 0 ] );
    CHECK( registry.get<scene::transform>( loaded->entities[ 1 ] ).scale == glm::vec3( 1.0f ) );   // 書いていない項目は既定の値
}

TEST_CASE_FIXTURE( scene_fixture, "シーン: 知らないコンポーネントと項目は警告にして飛ばし、コメントと末尾のカンマを許す" )
{
    auto loaded = load( R"({
        // コメント
        "format": "ne.scene",
        "version": 1,
        "entities": [
            { "id": 0, "components": {
                "transform": { "position": [ 0, 2, 0 ], "speed": 3, },
                "future_component": { "x": 1 },
            } },
        ],
    })" );
    REQUIRE_MESSAGE( loaded, ( loaded ? std::string() : loaded.error().message ) );
    REQUIRE( loaded->warnings.size() == 2 );
    CHECK( loaded->warnings[ 0 ].find( "entities[0].components.transform.speed" ) != std::string::npos );
    CHECK( loaded->warnings[ 1 ].find( "future_component" ) != std::string::npos );
    CHECK( registry.get<scene::transform>( loaded->entities[ 0 ] ).position == glm::vec3( 0.0f, 2.0f, 0.0f ) );
}

TEST_CASE_FIXTURE( scene_fixture, "シーン: 型の合わない値・無い id・壊れた JSON はエラーで、作りかけを消す" )
{
    const auto fails_with = [ & ]( std::string_view text, std::string_view expected ) {
        const auto loaded = load( text );
        REQUIRE_FALSE( loaded );
        INFO( loaded.error().message );
        CHECK( loaded.error().message.find( expected ) != std::string::npos );
        CHECK( registry.storage<entt::entity>().free_list() == 0 );   // 生きているエンティティは無い
    };
    fails_with( scene_text( R"({ "id": 0, "components": { "transform": { "position": [ 1, 2 ] } } })" ),
                "entities[0].components.transform.position: 3 個の数の配列" );
    fails_with( scene_text( R"({ "id": 0, "components": { "everything": { "small": 300 } } })" ), "u8 の範囲" );
    fails_with( scene_text( R"({ "id": 0, "components": { "everything": { "tint": "purple" } } })" ), "red、green、blue" );
    fails_with( scene_text( R"({ "id": 0, "components": { "everything": { "shape": { "triangle": {} } } } })" ), "circle、square" );
    fails_with( scene_text( R"({ "id": 0, "components": { "everything": { "target": 3 } } })" ), "id 3 のエンティティはありません" );
    fails_with( scene_text( R"({ "id": 0 }, { "id": 0 })" ), "id 0 が2回" );
    fails_with( scene_text( R"({ "id": 0, "parent": 1, "components": { "transform": {} } })" ), "entities[0].parent: id 1" );
    fails_with( scene_text( R"({ "id": 0, "parent": 1 }, { "id": 1, "parent": 0 })" ), "親子が輪" );
    fails_with( scene_text( R"({ "id": 0 }, { "id": 1, "parent": 0 })" ), "entities[1].parent: 親を持てません" );
    fails_with( scene_text( R"({ "id": 0, "components": { "everything": { "id": "xyz" } } })" ), "GUID として読めません" );
    fails_with( "{ \"format\": \"ne.scene\",\n  \"version\": 1,\n  \"entities\": [ { \"id\": 0 ] }", "行 3" );
    fails_with( R"({ "format": "other", "version": 1, "entities": [] })", "\"format\"" );
    fails_with( R"({ "format": "ne.scene", "version": 2, "entities": [] })", "\"version\"" );
    fails_with( R"({ "format": "ne.scene", "version": 0, "entities": [] })", "\"version\"" );   // ほかのバージョンは読まない
}

TEST_CASE_FIXTURE( scene_fixture, "シーン: 読む関数の無いアセットは警告にして空のまま" )
{
    scene::component_registry bare;
    bare.types().enumeration<color>( "color", { { "green", color::green } } );
    bare.types().structure<inner>( "inner" );
    bare.types().structure<circle>( "circle" );
    bare.types().structure<square>( "square" );
    bare.component<everything>( "everything" ).field<&everything::resource>( "resource" );
    const auto loaded = scene::load_scene(
        scene_text( R"({ "id": 0, "components": { "everything": { "resource": "0000000000000001000000000000000f" } } })" ), registry, bare );
    REQUIRE( loaded );
    CHECK( loaded->warnings.size() == 1 );
    CHECK_FALSE( registry.get<everything>( loaded->entities[ 0 ] ).resource );
}

TEST_CASE( "シーン: scene・anim・audio の標準のコンポーネントを登録して往復できる" )
{
    scene::component_registry components;
    scene::register_components( components );
    anim::register_components( components );
    audio::register_components( components );
    for( const std::string_view name : { "name", "transform", "mesh_renderer", "morph_weights", "directional_light", "point_light",
                                         "spot_light", "ambient_light", "camera", "fly_camera", "animator", "audio_source", "audio_listener" } )
    {
        CHECK_MESSAGE( components.find( name ) != nullptr, name );
    }

    entt::registry registry;
    const entt::entity e = registry.create();
    registry.emplace<scene::spot_light>( e, scene::spot_light{ .intensity = 42.0f, .outer_angle = 0.75f } );
    registry.emplace<audio::audio_source>( e, audio::audio_source{ .volume = 0.5f, .spatial = { .curve = audio::rolloff::linear } } );
    registry.emplace<anim::animator>( e ).layers.push_back( { .time = 1.25f, .loop = false } );

    entt::registry out;
    const auto loaded = scene::load_scene( scene::save_scene( registry, components ), out, components );
    REQUIRE( loaded );
    const entt::entity r = loaded->entities[ 0 ];
    CHECK( out.get<scene::spot_light>( r ).intensity == 42.0f );
    CHECK( out.get<scene::spot_light>( r ).outer_angle == 0.75f );
    CHECK( out.get<audio::audio_source>( r ).spatial.curve == audio::rolloff::linear );
    CHECK( out.get<audio::audio_source>( r ).volume == 0.5f );
    REQUIRE( out.get<anim::animator>( r ).layers.size() == 1 );
    CHECK( out.get<anim::animator>( r ).layers[ 0 ].time == 1.25f );
    CHECK_FALSE( out.get<anim::animator>( r ).layers[ 0 ].loop );
}

TEST_CASE_FIXTURE( scene_fixture, "プレハブ: 1つの scene_document から何回でも作り、毎回別のエンティティで参照も中で閉じる" )
{
    auto document = scene::scene_document::parse( scene_text( R"(
        { "id": 10, "components": { "name": { "value": "箱" }, "transform": {} } },
        { "id": 20, "parent": 10, "components": { "transform": { "position": [ 0, 1, 0 ] }, "everything": { "target": 10 } } })" ) );
    REQUIRE( document );
    CHECK( document->entity_count() == 2 );
    const scene::scene_document copy = document.value();   // コピーしても中身は共有する

    const entt::entity holder = registry.create();
    registry.emplace<scene::transform>( holder );
    const auto first = scene::instantiate( document.value(), registry, components, holder );
    const auto second = scene::instantiate( copy, registry, components, holder );
    REQUIRE( first );
    REQUIRE( second );
    CHECK( scene::parent_of( registry, first->entities[ 0 ] ) == holder );
    CHECK( scene::parent_of( registry, second->entities[ 0 ] ) == holder );
    CHECK( scene::parent_of( registry, first->entities[ 1 ] ) == first->entities[ 0 ] );
    CHECK( registry.get<everything>( first->entities[ 1 ] ).target == first->entities[ 0 ] );
    CHECK( registry.get<everything>( second->entities[ 1 ] ).target == second->entities[ 0 ] );
    std::vector<entt::entity> children;
    scene::for_each_child( registry, holder, [ & ]( entt::entity c ) { children.push_back( c ); } );
    CHECK( children == std::vector{ first->entities[ 0 ], second->entities[ 0 ] } );

    CHECK_FALSE( scene::instantiate( scene::scene_document{}, registry, components ) );   // 空
}

TEST_CASE_FIXTURE( scene_fixture, "プレハブ: シーンのアセット(file_assets)を読んで作る。読み込み中と読めないものはエラー" )
{
    const guid crate{ 7, 1 };
    const guid broken{ 7, 2 };
    const std::string text = scene_text( R"({ "id": 0, "components": { "name": { "value": "木箱" }, "transform": {} } })" );
    test::asset_folder folder;
    folder.add( crate, "scene", "crate.nscene", std::as_bytes( std::span( text ) ) );
    folder.add_broken( broken, "scene" );
    folder.finish();
    const std::unique_ptr<job::scheduler> jobs = job::scheduler::create( { .worker_threads = 1 } ).value();
    const asset::asset_database database = asset::asset_database::load( folder.path() ).value();
    scene::scene_assets scenes( database, *jobs );

    scene::scene_asset prefab = scenes.load( crate );
    scene::scene_asset bad = scenes.load( broken );
    CHECK_FALSE( scene::instantiate( prefab, registry, components ) );   // まだ読み込み中
    for( int i = 0; i < 2000 && ( prefab.state() == asset::asset_state::loading || bad.state() == asset::asset_state::loading ); ++i )
    {
        scenes.update();
        std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
    }
    REQUIRE( prefab.ready() );
    CHECK( bad.failed() );
    const auto made = scene::instantiate( prefab, registry, components );
    REQUIRE( made );
    CHECK( registry.get<scene::entity_name>( made->entities[ 0 ] ).value == "木箱" );
    const auto failed = scene::instantiate( bad, registry, components );
    REQUIRE_FALSE( failed );
    CHECK( failed.error().message.find( "読めませんでした" ) != std::string::npos );
    prefab.reset();
    bad.reset();
}

TEST_CASE( "component_changes: 登録したコンポーネントの付け外しと patch だけを記録する" )
{
    scene::component_registry components;
    scene::register_components( components );
    entt::registry registry;
    scene::component_changes changes( registry, components );

    const entt::entity a = registry.create();
    const entt::entity b = registry.create();
    CHECK( changes.empty() );
    registry.emplace<scene::transform>( a );
    CHECK( changes.contains( a ) );
    CHECK_FALSE( changes.contains( b ) );
    changes.clear();

    struct unregistered
    {
        int value = 0;
    };
    registry.emplace<unregistered>( b );   // 登録していない
    CHECK( changes.empty() );
    registry.patch<scene::transform>( a );
    registry.get<scene::transform>( a ).position.x = 1.0f;   // patch しない書き込みは記録されない
    CHECK( changes.entities().size() == 1 );
    changes.clear();
    registry.destroy( a );
    CHECK( changes.contains( a ) );
}

TEST_CASE_FIXTURE( scene_fixture, "save_entities: 選んだものを子ごと書き、中で指し合う値は読み直した先どうし、外を指す値は空" )
{
    const entt::entity outside = registry.create();
    registry.emplace<scene::entity_name>( outside, "外" );
    const entt::entity a = registry.create();
    registry.emplace<scene::entity_name>( a, "A" );
    registry.emplace<scene::transform>( a, scene::transform{ .position = glm::vec3( 1, 2, 3 ) } );
    const entt::entity child = registry.create();
    registry.emplace<scene::entity_name>( child, "A の子" );
    registry.emplace<scene::transform>( child );
    REQUIRE( scene::set_parent( registry, child, a ) );
    registry.emplace<everything>( a, everything{ .id = guid{ 1, 2 }, .target = child } );          // 中を指す
    registry.emplace<everything>( child, everything{ .id = guid{ 1, 3 }, .target = outside } );    // 外を指す
    const entt::entity b = registry.create();
    registry.emplace<scene::entity_name>( b, "B" );
    registry.emplace<scene::transform>( b );
    const entt::entity unpicked = registry.create();
    registry.emplace<scene::entity_name>( unpicked, "選ばない" );

    const std::array<entt::entity, 2> roots{ a, b };
    const std::string text = scene::save_entities( registry, components, roots );
    CHECK( text.find( "選ばない" ) == std::string::npos );
    CHECK( text.find( "\"外\"" ) == std::string::npos );

    entt::registry out;
    auto loaded = scene::load_scene( text, out, components );
    REQUIRE_MESSAGE( loaded, ( loaded ? std::string() : loaded.error().message + "\n" + text ) );
    REQUIRE( loaded->entities.size() == 3 );   // A、A の子、B
    const entt::entity a2 = scene::find_by_name( out, "A" );
    const entt::entity child2 = scene::find_by_name( out, "A の子" );
    REQUIRE( ( a2 != entt::null ) );
    CHECK( ( scene::parent_of( out, child2 ) == a2 ) );
    CHECK( ( scene::parent_of( out, scene::find_by_name( out, "B" ) ) == entt::null ) );
    CHECK( out.get<scene::transform>( a2 ).position == glm::vec3( 1, 2, 3 ) );
    CHECK( ( out.get<everything>( a2 ).target == child2 ) );
    CHECK( ( out.get<everything>( child2 ).target == entt::null ) );

    // 子だけを選べば、それがルート(親を書かない)
    const std::array<entt::entity, 1> only_child{ child };
    entt::registry other;
    auto again = scene::load_scene( scene::save_entities( registry, components, only_child ), other, components );
    REQUIRE( again );
    REQUIRE( again->entities.size() == 1 );
    CHECK( ( scene::parent_of( other, again->entities[ 0 ] ) == entt::null ) );
}

TEST_CASE( "シーン: プロジェクトの雛形のシーン(assets/scenes/main.nscene)が警告なく読め、箱と床が雛形の cube.gltf を指す。空と大気がある" )
{
    std::string text = test::read_text( std::filesystem::path( NE_TEST_SOURCE_DIR ) / "tools" / "project" / "templates" / "game" / "assets" / "scenes" / "main.nscene" );
    REQUIRE( !text.empty() );
    // {{guid:models/cube.gltf}} と雛形の言葉 {{text:<キー>}} はプロジェクトを作るときに置き換わる(ne/project/project.h)。
    // 言葉はここではキーにする(言語ごとの値は tests/project が確かめる)
    const guid cube{ 0x0123456789abcdefull, 0xfedcba9876543210ull };
    const auto replace_all = [ &text ]( std::string_view from, std::string_view to ) {
        for( std::size_t at = text.find( from ); at != std::string::npos; at = text.find( from, at + to.size() ) )
        {
            text.replace( at, from.size(), to );
        }
    };
    replace_all( "{{guid:models/cube.gltf}}", cube.to_string() );
    for( const std::string_view key : { "box", "floor", "sun", "camera" } )
    {
        replace_all( std::format( "{{{{text:{}}}}}", key ), key );
    }
    REQUIRE( text.find( "{{" ) == std::string::npos );

    scene::component_registry components;
    scene::register_components( components );
    std::vector<guid> meshes;
    components.types().asset_loader<render::gpu_mesh>( [ & ]( const guid& id ) {
        meshes.push_back( id );
        return asset::asset<render::gpu_mesh>();
    } );
    entt::registry registry;
    const auto loaded = scene::load_scene( text, registry, components );
    REQUIRE( loaded );
    CHECK( loaded->warnings.empty() );
    CHECK( meshes == std::vector<guid>{ cube, cube } );
    for( const std::string_view name : { "box", "floor", "sun", "camera" } )   // 雛形のコード(src/game.cpp)が名前で探すもの
    {
        CHECK_MESSAGE( ( scene::find_by_name( registry, name ) != entt::null ), name );
    }
    CHECK( registry.all_of<scene::camera>( scene::find_by_name( registry, "camera" ) ) );
    CHECK( registry.all_of<scene::directional_light>( scene::find_by_name( registry, "sun" ) ) );
    for( const entt::entity e : registry.view<scene::transform>() )
    {
        CHECK( glm::length( registry.get<scene::transform>( e ).rotation ) == doctest::Approx( 1.0f ).epsilon( 1e-5 ) );
    }
}
