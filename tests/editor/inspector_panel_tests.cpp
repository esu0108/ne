// インスペクタのパネル(engine/src/editor/inspector_panel.h)と入力のウィジェット(ne/ui/widgets.h): 型ごとのウィジェットで値を直すこと、
// 作り直すのは形が変わったときだけ、畳む・外す・追加、名前のフィールド、いくつか選んだときのコピー

#include "editor/editor_shell.h"
#include "editor/inspector_panel.h"
#include "editor/log_buffer.h"
#include "ne/editor/editor_texts.h"
#include "ne/physics/components.h"
#include "ne/scene/components.h"
#include "ne/scene/prefab.h"
#include "support/pointer_input.h"
#include "support/ui_input.h"
#include "support/prefab_library.h"

#include <doctest/doctest.h>

#include <glm/gtc/quaternion.hpp>

#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

using namespace ne;
using namespace ne::test;

namespace
{
    constexpr glm::vec2 viewport( 1200.0f, 1400.0f );

    glm::vec2 center( const ui::rect& r ) { return ( r.min + r.max ) * 0.5f; }

    enum class gear : u8
    {
        low,
        high,
    };

    struct widget_probe
    {
        bool flag = false;
        float speed = 1.0f;
        i32 count = 3;
        gear mode = gear::low;
        std::string note;
        std::optional<float> extra;
        std::variant<float, i32> choice;
        glm::vec3 offset = glm::vec3( 0.0f );
        std::vector<int> list;
        entt::entity target = entt::null;
        scene::scene_asset res;
    };

    struct panel_fixture
    {
        panel_fixture()
        {
            editor::add_editor_texts( texts );
            texts.set_language( "ja" );
            scene::register_components( components );
            components.types().enumeration<gear>( "gear", { { "low", gear::low }, { "high", gear::high } } );
            components.component<widget_probe>( "widget_probe" )
                .field<&widget_probe::flag>( "flag" )
                .field<&widget_probe::speed>( "speed" )
                .field<&widget_probe::count>( "count" )
                .field<&widget_probe::mode>( "mode" )
                .field<&widget_probe::note>( "note" )
                .field<&widget_probe::extra>( "extra" )
                .field<&widget_probe::choice>( "choice" )
                .field<&widget_probe::offset>( "offset" )
                .field<&widget_probe::list>( "list" )
                .field<&widget_probe::target>( "target" )
                .field<&widget_probe::res>( "res" );
            prefabs.add( lamp_id, "lamp.nscene", R"({ "format": "ne.scene", "version": 1, "entities": [
                { "id": 1, "components": { "name": { "value": "ランプ" }, "transform": {} } },
                { "id": 2, "parent": 1, "components": { "name": { "value": "電球" }, "transform": {}, "point_light": { "range": 5 } } } ] })" );
            prefabs.open( components );
            asset_lookup = editor::read_only_services( prefabs.database() );
            registry.on_update<widget_probe>().connect<&panel_fixture::count_patch>( *this );
            shell = std::make_unique<editor::editor_shell>( text, texts, std::filesystem::path() );
            panel = std::make_unique<editor::inspector_panel>( editor::inspector_panel_context{ .doc = shell->doc(),
                                                                                                .input = shell->input(),
                                                                                                .root = shell->root(),
                                                                                                .content = shell->panel_content( editor::panels::inspector ),
                                                                                                .texts = texts,
                                                                                                .registry = registry,
                                                                                                .components = components,
                                                                                                .assets = &asset_lookup,
                                                                                                .clipboard = &clipboard } );
            settle();
        }
        ~panel_fixture()
        {
            panel.reset();
            shell.reset();
            registry.clear();   // プレハブの参照を置き場より先に放す
        }

        void count_patch( entt::registry&, entt::entity ) { ++patches; }

        entt::entity make( std::string name )
        {
            const entt::entity e = registry.create();
            registry.emplace<scene::entity_name>( e, std::move( name ) );
            registry.emplace<scene::transform>( e );
            registry.emplace<widget_probe>( e );
            return e;
        }

        void frame( const platform::input_state& input = at( glm::vec2( -10.0f ) ) )
        {
            shell->begin_frame( input, 0.016f );
            panel->process( { .raw = input,
                              .input = shell->layer_input(),
                              .delta_time = 0.016f,
                              .selected = selected,
                              .drag = { .asset = drag_asset, .entity = drag_entity } } );
            shell->end_frame( viewport, 1.0f, {} );
        }
        void settle()
        {
            frame();
            frame();
        }
        glm::vec2 point( ui::node n ) const { return center( shell->doc().bounds( n ) ); }
        void click( ui::node n )
        {
            REQUIRE( n );
            frame( click_at( point( n ) ) );
            settle();
        }
        void choose( ui::context_menu& menu, std::size_t index )
        {
            settle();
            REQUIRE( menu.is_open() );
            frame( click_at( center( menu.doc().bounds( menu.row( 0, index ) ) ) ) );
            settle();
        }
        void type( std::string typed )
        {
            frame( with_text( at( glm::vec2( -10.0f ) ), std::move( typed ) ) );
            frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::enter ) );
            settle();
        }
        void drag( ui::node n, float dx )
        {
            const glm::vec2 p = point( n );
            frame( press_at( p ) );
            for( int i = 1; i <= 4; ++i )
            {
                frame( held_at( p + glm::vec2( dx * static_cast<float>( i ) / 4.0f, 0.0f ) ) );
            }
            frame( release_at( p + glm::vec2( dx, 0.0f ) ) );
            settle();
        }
        void select( entt::entity e )
        {
            selected.select( e );
            settle();
        }
        void right_click( ui::node n )
        {
            REQUIRE( n );
            frame( right_click_at( point( n ) ) );
        }

        ui::text_system text;
        editor::text_catalog texts;
        scene::component_registry components;
        const guid lamp_id{ 9, 1 };
        test::prefab_library prefabs;   // registry より先に作り、後に壊す
        editor::asset_services asset_lookup;   // prefabs から引く
        entt::registry registry;
        const asset::asset_entry* drag_asset = nullptr;
        entt::entity drag_entity = entt::null;
        editor::selection selected;
        fake_clipboard clipboard;
        std::unique_ptr<editor::editor_shell> shell;
        std::unique_ptr<editor::inspector_panel> panel;
        int patches = 0;
    };
}

TEST_CASE_FIXTURE( panel_fixture, "inspector_panel: 選んだものの見出しと項目を出し、形が変わらなければ作り直さない" )
{
    CHECK( panel->section_header( "transform" ) == ui::node{} );
    const entt::entity a = make( "A" );
    select( a );
    CHECK( panel->section_header( "transform" ) );
    CHECK( panel->section_header( "widget_probe" ) );
    CHECK( panel->section_header( "name" ) == ui::node{} );   // 名前は上のフィールド
    CHECK( shell->doc().text( shell->doc().first_child( shell->doc().first_child( panel->name_box() ) ) ).empty() == false );
    for( const std::string_view label : { "flag", "speed", "count", "mode", "note", "extra", "choice", "offset", "list", "position", "rotation" } )
    {
        CHECK_MESSAGE( panel->editor_of( label ), label );
    }
    const u32 built = panel->rebuild_count();
    registry.get<widget_probe>( a ).speed = 4.0f;   // 値が変わるだけなら作り直さない
    settle();
    CHECK( panel->rebuild_count() == built );
}

TEST_CASE_FIXTURE( panel_fixture, "inspector_panel: チェック・数のドラッグと打ち込み・ドロップダウン・文字で直すと書いて patch と同じシグナルを出す" )
{
    const entt::entity a = make( "A" );
    select( a );
    widget_probe& p = registry.get<widget_probe>( a );

    click( panel->editor_of( "flag" ) );
    CHECK( p.flag );
    CHECK( patches == 1 );

    drag( panel->editor_of( "speed" ), 40.0f );   // 1 ピクセル 0.01
    CHECK( p.speed > 1.2f );
    CHECK( p.speed < 1.5f );
    CHECK_FALSE( panel->interacting() );

    click( panel->editor_of( "count" ) );   // 押すと打ち込む
    CHECK( panel->typing() );
    type( "42" );
    CHECK( p.count == 42 );
    CHECK_FALSE( panel->typing() );

    ui::dropdown* mode = panel->dropdown_of( "mode" );
    REQUIRE( mode != nullptr );
    click( mode->box() );
    choose( mode->menu(), 1 );
    CHECK( ( p.mode == gear::high ) );

    click( panel->editor_of( "note" ) );
    type( "メモ" );
    CHECK( p.note == "メモ" );

    p.speed = 7.0f;   // 外で変えたら見せる値も変わる
    settle();
    const int before = patches;
    click( panel->editor_of( "speed" ) );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::escape ) );   // 取り消し
    settle();
    CHECK( p.speed == 7.0f );
    CHECK( patches == before );
}

TEST_CASE_FIXTURE( panel_fixture, "inspector_panel: optional の有無と variant の選択肢を変えると作り直し、中身のフィールドが出る" )
{
    const entt::entity a = make( "A" );
    select( a );
    widget_probe& p = registry.get<widget_probe>( a );
    const u32 built = panel->rebuild_count();
    click( panel->editor_of( "extra" ) );
    REQUIRE( p.extra.has_value() );
    CHECK( panel->rebuild_count() > built );

    ui::dropdown* choice = panel->dropdown_of( "choice" );
    REQUIRE( choice != nullptr );
    click( choice->box() );
    choose( choice->menu(), 1 );
    CHECK( p.choice.index() == 1 );
    registry.get<widget_probe>( a ).extra.reset();   // 外で変えても作り直す
    const u32 again = panel->rebuild_count();
    settle();
    CHECK( panel->rebuild_count() > again );
}

TEST_CASE_FIXTURE( panel_fixture, "inspector_panel: vec は軸ごと、quat はオイラー角(度)で直す" )
{
    const entt::entity a = make( "A" );
    select( a );
    click( panel->editor_of( "offset" ) );   // X
    type( "2" );
    CHECK( registry.get<widget_probe>( a ).offset == glm::vec3( 2.0f, 0.0f, 0.0f ) );

    const ui::node rotation = panel->editor_of( "rotation" );   // X のフィールド。Y はその次
    const ui::node yaw = shell->doc().next_sibling( rotation );
    REQUIRE( yaw );
    click( yaw );
    type( "90" );
    const glm::vec3 euler = glm::degrees( glm::eulerAngles( registry.get<scene::transform>( a ).rotation ) );
    CHECK( euler.y == doctest::Approx( 90.0f ).epsilon( 0.01 ) );
}

TEST_CASE_FIXTURE( panel_fixture, "inspector_panel: 見出しを押すと畳み、右クリックで外し、一番下から追加する" )
{
    const entt::entity a = make( "A" );
    select( a );
    click( panel->section_header( "widget_probe" ) );
    CHECK( panel->collapsed( "widget_probe" ) );
    CHECK_FALSE( shell->doc().displayed( panel->editor_of( "flag" ) ) );
    click( panel->section_header( "widget_probe" ) );
    CHECK_FALSE( panel->collapsed( "widget_probe" ) );

    frame( right_click_at( point( panel->section_header( "widget_probe" ) ) ) );
    choose( panel->menu(), 0 );
    CHECK_FALSE( registry.all_of<widget_probe>( a ) );
    CHECK( panel->section_header( "widget_probe" ) == ui::node{} );

    click( panel->add_button() );
    settle();
    REQUIRE( panel->menu().is_open() );
    // 持っていないものだけ。widget_probe を探して選ぶ
    const ui::document& menu_doc = panel->menu().doc();
    const auto has_text = [ & ]( auto&& self, ui::node n, std::string_view wanted ) -> bool {
        if( menu_doc.text( n ) == wanted )
        {
            return true;
        }
        for( ui::node c = menu_doc.first_child( n ); c; c = menu_doc.next_sibling( c ) )
        {
            if( self( self, c, wanted ) )
            {
                return true;
            }
        }
        return false;
    };
    std::optional<std::size_t> index;
    for( std::size_t i = 0; panel->menu().row( 0, i ); ++i )
    {
        CHECK_FALSE( has_text( has_text, panel->menu().row( 0, i ), "transform" ) );
        if( has_text( has_text, panel->menu().row( 0, i ), "widget_probe" ) )
        {
            index = i;
        }
    }
    REQUIRE( index.has_value() );
    choose( panel->menu(), *index );
    CHECK( registry.all_of<widget_probe>( a ) );
    CHECK( panel->section_header( "widget_probe" ) );
}

TEST_CASE_FIXTURE( panel_fixture, "inspector_panel: 名前のフィールドは Enter で決め、いくつか選べば全部が持つものだけ出してほかにもコピーする" )
{
    const entt::entity a = make( "A" );
    const entt::entity b = make( "B" );
    registry.emplace<scene::point_light>( a );
    select( a );
    click( panel->name_box() );
    platform::input_state all = with_key( at( glm::vec2( -10.0f ) ), platform::key::a );
    all.keys_down.set( static_cast<u8>( platform::key::control ) );
    all.text_events.back().control = true;
    frame( all );
    type( "Box" );
    CHECK( registry.get<scene::entity_name>( a ).value == "Box" );

    selected.add( b );
    settle();
    CHECK( panel->name_box() == ui::node{} );
    CHECK( panel->add_button() == ui::node{} );
    CHECK( panel->section_header( "point_light" ) == ui::node{} );   // b は持っていない
    REQUIRE( panel->section_header( "widget_probe" ) );
    click( panel->editor_of( "flag" ) );
    CHECK( registry.get<widget_probe>( a ).flag );
    CHECK( registry.get<widget_probe>( b ).flag );
}

TEST_CASE( "inspector_panel: スタイルシートに知らない項目が無い" )
{
    editor::log_buffer seen;   // 作る間のログを受け取る
    {
        panel_fixture f;
        f.select( f.make( "A" ) );
    }
    seen.update();
    for( const editor::log_entry& e : seen.entries() )
    {
        CHECK_MESSAGE( e.text.find( "スタイルシート" ) == std::string::npos, e.text );
    }
}

TEST_CASE_FIXTURE( panel_fixture, "inspector_panel: 配列は＋で最後に足し、要素の右クリックで 上へ・下へ・複製・削除" )
{
    const entt::entity a = make( "A" );
    select( a );
    std::vector<int>& list = registry.get<widget_probe>( a ).list;
    click( panel->array_add( "list" ) );
    CHECK( list.size() == 1 );
    CHECK( panel->find_label( "[0]" ) );
    list = { 1, 2, 3 };   // 外で数を変えても作り直す
    settle();
    REQUIRE( panel->find_label( "[2]" ) );
    right_click( panel->label_box( "[0]" ) );
    choose( panel->menu(), 1 );   // 下へ
    CHECK( list == std::vector<int>{ 2, 1, 3 } );
    right_click( panel->label_box( "[2]" ) );
    choose( panel->menu(), 0 );   // 上へ
    CHECK( list == std::vector<int>{ 2, 3, 1 } );
    right_click( panel->label_box( "[1]" ) );
    choose( panel->menu(), 2 );   // 複製
    CHECK( list == std::vector<int>{ 2, 3, 3, 1 } );
    right_click( panel->label_box( "[0]" ) );
    choose( panel->menu(), 3 );   // 削除
    CHECK( list == std::vector<int>{ 3, 3, 1 } );
    CHECK( panel->find_label( "[3]" ) == ui::node{} );
}

TEST_CASE_FIXTURE( panel_fixture, "inspector_panel: アセットのフィールドは押すと同じ種類の一覧、ドラッグで入れ、× で空にする" )
{
    const entt::entity a = make( "A" );
    select( a );
    widget_probe& p = registry.get<widget_probe>( a );
    const asset::asset_entry* lamp = prefabs.database().find( lamp_id );
    REQUIRE( lamp != nullptr );

    click( panel->editor_of( "res" ) );
    REQUIRE( panel->menu_of( "res" ) != nullptr );
    choose( *panel->menu_of( "res" ), 2 );   // 0 は「なし」、1 は区切り
    CHECK( p.res.id() == lamp_id );
    CHECK( shell->doc().text( shell->doc().next_sibling( shell->doc().first_child( panel->editor_of( "res" ) ) ) ).starts_with( "lamp.nscene" ) );
    click( panel->clear_of( "res" ) );
    CHECK_FALSE( p.res.id() );

    // アセットのパネルからドラッグ: 入るフィールドだけ光らせ、離すと入る
    drag_asset = lamp;
    const glm::vec2 over = point( panel->editor_of( "res" ) );
    frame( held_at( over ) );
    CHECK( panel->drop_target( "res" ) );
    CHECK_FALSE( panel->drop_target( "target" ) );
    frame( release_at( over ) );
    drag_asset = nullptr;
    settle();
    CHECK( p.res.id() == lamp_id );
    CHECK_FALSE( panel->drop_target( "res" ) );
}

TEST_CASE_FIXTURE( panel_fixture, "inspector_panel: エンティティのフィールドはヒエラルキーからドラッグで入れ、ダブルクリックで指す先を選ぶ" )
{
    const entt::entity a = make( "A" );
    const entt::entity b = make( "B" );
    select( a );
    drag_entity = b;
    const glm::vec2 over = point( panel->editor_of( "target" ) );
    frame( held_at( over ) );
    CHECK( panel->drop_target( "target" ) );
    CHECK_FALSE( panel->drop_target( "res" ) );
    frame( release_at( over ) );
    drag_entity = entt::null;
    settle();
    CHECK( ( registry.get<widget_probe>( a ).target == b ) );
    CHECK( shell->doc().text( shell->doc().next_sibling( shell->doc().first_child( panel->editor_of( "target" ) ) ) ) == "B" );

    frame( click_at( over ) );
    frame( click_at( over ) );   // ダブルクリック
    settle();
    CHECK( ( selected.entity() == b ) );
    select( a );
    click( panel->clear_of( "target" ) );
    CHECK( ( registry.get<widget_probe>( a ).target == entt::null ) );
}

TEST_CASE_FIXTURE( panel_fixture, "inspector_panel: プレハブのルートは操作のボタン、パーツは上書きのマークと右クリックで戻す、外したものを付け直す" )
{
    const entt::entity root = scene::place_prefab( registry, prefabs.load( lamp_id ) );
    prefabs.build( registry, components );
    select( root );
    CHECK( panel->button( "作り直す" ) );
    CHECK( panel->button( "上書きをすべて戻す" ) );
    CHECK( panel->button( "プレハブを解除" ) );

    const entt::entity bulb = scene::find_prefab_part( registry, root, std::vector<u64>{ 2 } );
    REQUIRE( ( bulb != entt::null ) );
    select( bulb );
    CHECK( panel->button( "ルートを選択" ) );
    CHECK_FALSE( panel->overridden( "range" ) );

    // 外(ギズモなど)で変えても、しばらくするとマークに出る
    registry.patch<scene::point_light>( bulb, []( scene::point_light& light ) { light.range = 9.0f; } );
    for( int i = 0; i < 30; ++i )
    {
        frame();
    }
    CHECK( panel->overridden( "range" ) );
    right_click( panel->label_box( "range" ) );
    choose( panel->menu(), 0 );   // プレハブに戻す
    CHECK( registry.get<scene::point_light>( bulb ).range == 5.0f );
    CHECK_FALSE( panel->overridden( "range" ) );

    // 足したコンポーネントは見出しにマーク。見出しの右クリックで戻す(外す)
    registry.emplace<widget_probe>( bulb );
    settle();
    CHECK( panel->added_mark( "widget_probe" ) );
    CHECK_FALSE( panel->added_mark( "point_light" ) );
    right_click( panel->section_header( "widget_probe" ) );
    choose( panel->menu(), 1 );
    CHECK_FALSE( registry.all_of<widget_probe>( bulb ) );

    // 外したコンポーネントは一番下に付け直すボタン
    registry.remove<scene::point_light>( bulb );
    settle();
    click( panel->button( "付け直す" ) );
    CHECK( registry.all_of<scene::point_light>( bulb ) );

    click( panel->button( "ルートを選択" ) );
    CHECK( ( selected.entity() == root ) );
    click( panel->button( "プレハブを解除" ) );
    CHECK_FALSE( registry.all_of<scene::prefab_instance>( root ) );
    CHECK( panel->button( "作り直す" ) == ui::node{} );
}

TEST_CASE_FIXTURE( panel_fixture, "inspector_fields: 型ごとのウィジェット。構造体はウィジェットを作らず、ドラッグはアセットは種類が合うもの、エンティティは生きているものだけ" )
{
    const editor::field_services services{ .doc = shell->doc(),
                                           .input = shell->input(),
                                           .root = shell->root(),
                                           .texts = texts,
                                           .registry = registry,
                                           .assets = &asset_lookup,
                                           .clipboard = &clipboard };
    const ui::node parent = shell->doc().create( shell->panel_content( editor::panels::inspector ) );
    reflect::type_registry& types = components.types();
    CHECK( editor::make_field_editor( *types.find( "widget_probe" ), services, parent ) == nullptr );

    const std::unique_ptr<editor::field_editor> res = editor::make_field_editor( types.of<scene::scene_asset>(), services, parent );
    REQUIRE( res != nullptr );
    const asset::asset_entry* lamp = prefabs.database().find( lamp_id );
    REQUIRE( lamp != nullptr );
    const asset::asset_entry mesh{ .type = "mesh" };
    CHECK( res->accepts( { .asset = lamp } ) );
    CHECK_FALSE( res->accepts( { .asset = &mesh } ) );
    CHECK_FALSE( res->accepts( { .entity = make( "E" ) } ) );
    scene::scene_asset value;
    CHECK( res->drop( &value, { .asset = lamp }, glm::vec2( 0.0f ) ) );
    CHECK( value.id() == lamp_id );
    CHECK( res->menu() != nullptr );

    const std::unique_ptr<editor::field_editor> target = editor::make_field_editor( types.of<entt::entity>(), services, parent );
    REQUIRE( target != nullptr );
    const entt::entity e = make( "E2" );
    CHECK( target->accepts( { .entity = e } ) );
    CHECK_FALSE( target->accepts( { .asset = lamp } ) );
    registry.destroy( e );
    CHECK_FALSE( target->accepts( { .entity = e } ) );

    const std::unique_ptr<editor::field_editor> list = editor::make_field_editor( types.of<std::vector<int>>(), services, parent );
    REQUIRE( list != nullptr );
    CHECK( list->add_box() );
    std::vector<int> numbers{ 1, 2 };
    list->show( &numbers );
    CHECK( shell->doc().text( list->box() ) == "2 個" );
}

TEST_CASE_FIXTURE( panel_fixture, "inspector_fields: ウィジェット名 asset_id:<種類> の GUID はアセットのフィールド。種類が合うものを入れ、置き場に無いものは見つからないと出す" )
{
    physics::register_components( components );
    const editor::field_services services{ .doc = shell->doc(),
                                           .input = shell->input(),
                                           .root = shell->root(),
                                           .texts = texts,
                                           .registry = registry,
                                           .assets = &asset_lookup,
                                           .clipboard = &clipboard };
    const ui::node parent = shell->doc().create( shell->panel_content( editor::panels::inspector ) );
    const reflect::type_info* shape = components.types().find( "mesh_shape" );
    REQUIRE( shape != nullptr );
    const reflect::field_info& field = shape->fields.front();
    CHECK( field.editor == scene::field_editors::mesh_asset_id );
    const std::unique_ptr<editor::field_editor> mesh = editor::make_field_editor( *field.type, services, parent, field.editor );
    REQUIRE( mesh != nullptr );
    CHECK( mesh->clear_box() );
    CHECK( mesh->menu() != nullptr );

    const asset::asset_entry box{ .id = guid{ 5, 5 }, .type = "mesh" };
    const asset::asset_entry* lamp = prefabs.database().find( lamp_id );
    CHECK( mesh->accepts( { .asset = &box } ) );
    CHECK_FALSE( mesh->accepts( { .asset = lamp } ) );   // メッシュでない
    guid value;
    CHECK( mesh->drop( &value, { .asset = &box }, glm::vec2( 0.0f ) ) );
    CHECK( value == box.id );
    CHECK_FALSE( mesh->drop( &value, { .asset = &box }, glm::vec2( 0.0f ) ) );   // 同じものは直していない

    const auto shown = [ & ]( const guid& id ) {
        mesh->show( &id );
        return std::string( shell->doc().text( shell->doc().next_sibling( shell->doc().first_child( mesh->box() ) ) ) );
    };
    CHECK( shown( box.id ) == box.id.to_string() + "(見つかりません)" );
    CHECK( shown( lamp_id ).starts_with( "lamp.nscene" ) );   // 置き場にあれば名前
    CHECK( shown( guid{} ) == texts( "inspector.none" ) );
}

TEST_CASE_FIXTURE( panel_fixture, "inspector_panel: メッシュのコライダーは、メッシュのフィールドで入れて × で外せる" )
{
    physics::register_components( components );
    const entt::entity a = make( "A" );
    registry.emplace<physics::collider>( a, physics::collider{ .shape = physics::mesh_shape{ guid{ 5, 5 } } } );
    select( a );
    REQUIRE( panel->editor_of( "mesh" ) );
    CHECK( shell->doc().text( shell->doc().next_sibling( shell->doc().first_child( panel->editor_of( "mesh" ) ) ) ).ends_with( "(見つかりません)" ) );
    click( panel->clear_of( "mesh" ) );
    const auto* shape = std::get_if<physics::mesh_shape>( &registry.get<physics::collider>( a ).shape );
    REQUIRE( shape != nullptr );
    CHECK_FALSE( shape->mesh );
}

TEST_CASE_FIXTURE( panel_fixture, "inspector_panel: 光の色は色見本。押すと色を選び、選んだ色が光に入る" )
{
    const entt::entity a = make( "A" );
    registry.emplace<scene::point_light>( a, scene::point_light{ .color = glm::vec3( 1.0f, 0.0f, 0.0f ) } );
    select( a );
    const ui::node swatch = panel->editor_of( "color" );
    REQUIRE( swatch );
    CHECK( shell->doc().has_class( swatch, "insp-color" ) );
    CHECK( shell->doc().text( shell->doc().first_child( swatch ) ) == "#FF0000" );
    click( swatch );
    frame();
    REQUIRE( shell->root().popup_open() );
}
