// エディタのヒエラルキーのパネル(engine/src/editor/hierarchy_panel.h): 行の並べ方(開閉・検索)、変わったときだけ作り直す、
// 選ぶ・外で選んだものを見せる、キー、名前を変える、ドラッグで親を付け替える、右クリックのメニュー

#include "editor/editor_shell.h"
#include "editor/entity_label.h"
#include "editor/hierarchy_panel.h"
#include "ne/editor/editor_texts.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"
#include "support/pointer_input.h"
#include "support/ui_input.h"

#include <doctest/doctest.h>

#include <memory>
#include <string>

using namespace ne;
using namespace ne::test;
using editor::hierarchy_row;

namespace
{
    constexpr glm::vec2 viewport( 1200.0f, 800.0f );

    glm::vec2 center( const ui::rect& r ) { return ( r.min + r.max ) * 0.5f; }

    struct hierarchy_fixture
    {
        hierarchy_fixture()
        {
            editor::add_editor_texts( texts );
            texts.set_language( "ja" );
            scene::register_components( components );
            shell = std::make_unique<editor::editor_shell>( text, texts, std::filesystem::path() );
            panel = std::make_unique<editor::hierarchy_panel>( editor::hierarchy_context{ .doc = shell->doc(),
                                                                                         .input = shell->input(),
                                                                                         .root = shell->root(),
                                                                                         .content = shell->panel_content( editor::panels::hierarchy ),
                                                                                         .texts = texts,
                                                                                         .registry = registry,
                                                                                         .components = components,
                                                                                         .clipboard = &clipboard } );
            frame();
        }
        ~hierarchy_fixture()
        {
            panel.reset();
            shell.reset();
        }

        void frame( const platform::input_state& input = at( glm::vec2( -10.0f ) ) )
        {
            shell->begin_frame( input, 0.016f );
            panel->process( { .raw = input, .input = shell->layer_input(), .delta_time = 0.016f, .selected = selected, .drag = external } );
            shell->end_frame( viewport, 1.0f, {} );
        }
        void settle()
        {
            frame();
            frame();
        }

        entt::entity make( std::string name, entt::entity parent = entt::null )
        {
            const entt::entity e = registry.create();
            registry.emplace<scene::entity_name>( e, std::move( name ) );
            registry.emplace<scene::transform>( e );
            if( parent != entt::null )
            {
                REQUIRE( scene::set_parent( registry, e, parent, false ) );
            }
            return e;
        }

        std::vector<std::string> names() const
        {
            std::vector<std::string> out;
            for( const hierarchy_row& r : panel->rows() )
            {
                out.push_back( std::string( r.depth * 2, ' ' ) + editor::entity_label( registry, r.entity ) );
            }
            return out;
        }

        ui::rect row_box( entt::entity e )
        {
            const auto row = panel->row_of( e );
            REQUIRE( row );
            const ui::node n = panel->list().node_of( *row );
            REQUIRE( n.valid() );
            return shell->doc().bounds( n );
        }
        glm::vec2 row_point( entt::entity e ) { return center( row_box( e ) ) + glm::vec2( 30.0f, 0.0f ); }   // 名前の辺り
        glm::vec2 arrow_point( entt::entity e )
        {
            const ui::node item = panel->list().node_of( *panel->row_of( e ) );
            return center( shell->doc().bounds( shell->doc().first_child( item ) ) );
        }
        glm::vec2 empty_point()
        {
            const ui::rect r = shell->doc().bounds( shell->panel_content( editor::panels::hierarchy ) );
            return glm::vec2( center( r ).x, r.max.y - 10.0f );
        }
        void click( glm::vec2 p )
        {
            frame( click_at( p ) );
            frame();
        }

        ui::text_system text;
        editor::text_catalog texts;
        scene::component_registry components;
        entt::registry registry;
        editor::selection selected;
        editor::drag_payload external;   // ほかのパネルからドラッグしているもの
        fake_clipboard clipboard;
        std::unique_ptr<editor::editor_shell> shell;
        std::unique_ptr<editor::hierarchy_panel> panel;
    };
}

TEST_CASE_FIXTURE( hierarchy_fixture, "hierarchy_panel: ルートは作った順、子は閉じている。開くと字下げして並び、変わったときだけ作り直す" )
{
    const entt::entity a = make( "A" );
    const entt::entity b = make( "B" );
    const entt::entity a1 = make( "A1", a );
    make( "A2", a );
    make( "A1x", a1 );
    settle();
    CHECK( names() == std::vector<std::string>{ "A", "B" } );
    CHECK( panel->rows()[ 0 ].has_children );
    CHECK_FALSE( panel->rows()[ 1 ].has_children );

    panel->set_expanded( a, true );
    panel->set_expanded( a1, true );
    settle();
    CHECK( names() == std::vector<std::string>{ "A", "  A1", "    A1x", "  A2", "B" } );

    // 変わらなければ作り直さない(transform の patch でも、親が同じなら)
    const u32 built = panel->rebuild_count();
    registry.patch<scene::transform>( a1, []( scene::transform& t ) { t.position.x = 3.0f; } );
    settle();
    CHECK( panel->rebuild_count() == built );

    // 親の付け替え・名前・作成・破棄で作り直す
    REQUIRE( scene::set_parent( registry, b, a1, true ) );
    frame();
    CHECK( panel->rebuild_count() == built + 1 );
    CHECK( names() == std::vector<std::string>{ "A", "  A1", "    A1x", "    B", "  A2" } );
    registry.replace<scene::entity_name>( b, "Bee" );
    frame();
    CHECK( names()[ 3 ] == "    Bee" );
    scene::destroy_recursive( registry, a1 );
    frame();
    CHECK( names() == std::vector<std::string>{ "A", "  A2" } );
}

TEST_CASE_FIXTURE( hierarchy_fixture, "hierarchy_panel: クリックで選び、▸ で開き、空いた所で外す。外で選んだら親を開いて見せる" )
{
    const entt::entity a = make( "A" );
    const entt::entity a1 = make( "A1", a );
    const entt::entity deep = make( "deep", a1 );
    settle();
    click( row_point( a ) );
    CHECK( ( selected.entity() == a ) );
    CHECK( shell->doc().has_class( panel->list().node_of( 0 ), "selected" ) );
    click( arrow_point( a ) );
    CHECK( panel->expanded( a ) );
    CHECK( names() == std::vector<std::string>{ "A", "  A1" } );
    CHECK( ( selected.entity() == a ) );   // ▸ は選ばない
    click( empty_point() );
    CHECK( selected.empty() );

    selected.select( deep );   // シーンのクリックなど
    settle();
    CHECK( panel->expanded( a1 ) );
    REQUIRE( panel->row_of( deep ) );
    CHECK( shell->doc().has_class( panel->list().node_of( *panel->row_of( deep ) ), "selected" ) );

    registry.destroy( deep );
    frame();
    CHECK( selected.empty() );   // 消えたら外す
}

TEST_CASE_FIXTURE( hierarchy_fixture, "hierarchy_panel: 検索は名前に含むもの(英字は大文字と小文字を区別しない)を平らに並べる" )
{
    const entt::entity a = make( "Player" );
    make( "Gun", a );
    make( "player_spawn" );
    make( "Enemy" );
    settle();
    click( center( shell->doc().bounds( panel->search().box() ) ) );
    frame( with_text( at( glm::vec2( -10.0f ) ), "PLAY" ) );
    settle();
    CHECK( names() == std::vector<std::string>{ "Player", "player_spawn" } );
    frame( with_text( at( glm::vec2( -10.0f ) ), "zzz" ) );
    settle();
    CHECK( panel->rows().empty() );
}

TEST_CASE_FIXTURE( hierarchy_fixture, "hierarchy_panel: パネルを押した後は ↑↓ ← → で動かし、Delete で子ごと消す" )
{
    const entt::entity a = make( "A" );
    const entt::entity a1 = make( "A1", a );
    make( "A1x", a1 );
    const entt::entity b = make( "B" );
    settle();
    click( row_point( a ) );
    REQUIRE( panel->active() );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::right ) );   // 開く
    settle();
    CHECK( panel->expanded( a ) );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::right ) );   // 最初の子へ
    CHECK( ( selected.entity() == a1 ) );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::down ) );
    CHECK( ( selected.entity() == b ) );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::up ) );
    CHECK( ( selected.entity() == a1 ) );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::left ) );   // 閉じていれば親へ
    CHECK( ( selected.entity() == a ) );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::delete_key ) );
    settle();
    CHECK_FALSE( registry.valid( a ) );
    CHECK_FALSE( registry.valid( a1 ) );
    CHECK( selected.empty() );
    CHECK( names() == std::vector<std::string>{ "B" } );

    // ほかを押したらキーを使わない
    frame( click_at( glm::vec2( 600.0f, 400.0f ) ) );   // シーンのパネル
    CHECK_FALSE( panel->active() );
}

TEST_CASE_FIXTURE( hierarchy_fixture, "hierarchy_panel: ダブルクリックか F2 で名前を変え、Enter で決め、Esc でやめる" )
{
    const entt::entity a = make( "A" );
    settle();
    frame( double_click_at( row_point( a ) ) );
    settle();
    REQUIRE( panel->renaming() );
    CHECK( panel->typing() );
    CHECK( panel->rename_field().text() == "A" );
    frame( with_text( at( glm::vec2( -10.0f ) ), "Hero" ) );   // 全部を選んでいるので置き換わる
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::enter ) );
    settle();
    CHECK_FALSE( panel->renaming() );
    CHECK( registry.get<scene::entity_name>( a ).value == "Hero" );
    CHECK( names() == std::vector<std::string>{ "Hero" } );

    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::f2 ) );   // パネルを押した後
    settle();
    REQUIRE( panel->renaming() );
    frame( with_text( at( glm::vec2( -10.0f ) ), "Nope" ) );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::escape ) );
    settle();
    CHECK_FALSE( panel->renaming() );
    CHECK( registry.get<scene::entity_name>( a ).value == "Hero" );
}

TEST_CASE_FIXTURE( hierarchy_fixture, "hierarchy_panel: 行をドラッグして別の行の子に、空いた所でルートに。自分の子孫には落とせない" )
{
    const entt::entity a = make( "A" );
    const entt::entity b = make( "B" );
    const entt::entity b1 = make( "B1", b );
    settle();
    const auto drag = [ & ]( entt::entity from, glm::vec2 to ) {
        const glm::vec2 start = row_point( from );
        frame( press_at( start ) );
        frame( held_at( start + glm::vec2( 0.0f, 8.0f ) ) );
        frame( held_at( to ) );
        frame( held_at( to ) );
        frame( release_at( to ) );
        settle();
    };
    drag( a, row_point( b ) );
    CHECK( ( scene::parent_of( registry, a ) == b ) );
    CHECK( panel->expanded( b ) );
    CHECK( ( selected.entity() == a ) );
    CHECK( names() == std::vector<std::string>{ "B", "  B1", "  A" } );

    drag( b, row_point( b1 ) );   // 自分の子へは落とせない
    CHECK( ( scene::parent_of( registry, b ) == entt::null ) );

    drag( a, empty_point() );   // ルートの最後へ
    CHECK( ( scene::parent_of( registry, a ) == entt::null ) );
    CHECK( names() == std::vector<std::string>{ "B", "  B1", "A" } );
}

TEST_CASE_FIXTURE( hierarchy_fixture, "hierarchy_panel: 右クリックのメニューで子を作り(名前の入力が始まる)、削除する。「＋」はルートに作る" )
{
    const entt::entity a = make( "A" );
    settle();
    const auto choose = [ & ]( std::size_t index ) {
        settle();
        ui::context_menu& menu = panel->menu();
        REQUIRE( menu.is_open() );
        const glm::vec2 p = center( menu.doc().bounds( menu.row( 0, index ) ) );
        frame( click_at( p ) );
        settle();
    };
    frame( right_click_at( row_point( a ) ) );
    CHECK( ( selected.entity() == a ) );
    choose( 0 );   // 子を作成
    REQUIRE( panel->renaming() );
    const entt::entity child = selected.entity();
    CHECK( ( scene::parent_of( registry, child ) == a ) );
    CHECK( names() == std::vector<std::string>{ "A", "  新しいエンティティ" } );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::enter ) );
    settle();

    frame( right_click_at( row_point( a ) ) );
    choose( 9 );   // 子を作成・区切り・切り取り・コピー・貼り付け・子として貼り付け・区切り・複製・名前を変更・削除(置けるアセットが無いので「アセットを配置」は出ない)
    CHECK_FALSE( registry.valid( a ) );
    CHECK_FALSE( registry.valid( child ) );

    click( center( shell->doc().bounds( panel->add_button() ) ) );
    choose( 0 );
    CHECK( names() == std::vector<std::string>{ "新しいエンティティ" } );
    CHECK( ( scene::parent_of( registry, selected.entity() ) == entt::null ) );
}

TEST_CASE_FIXTURE( hierarchy_fixture, "hierarchy_panel: 行の上下の端に落とすと兄弟の前か後に入れ、線を出す" )
{
    const entt::entity p = make( "P" );
    const entt::entity a = make( "A", p );
    const entt::entity b = make( "B", p );
    const entt::entity c = make( "C", p );
    const entt::entity r = make( "R" );
    panel->set_expanded( p, true );
    settle();
    const auto edge = [ & ]( entt::entity e, float t ) {
        const ui::rect box = row_box( e );
        return glm::vec2( box.min.x + 60.0f, box.min.y + box.height() * t );
    };
    const auto start_drag = [ & ]( entt::entity from ) {
        const glm::vec2 start = row_point( from );
        frame( press_at( start ) );
        frame( held_at( start + glm::vec2( 0.0f, 8.0f ) ) );
    };
    const auto finish = [ & ]( glm::vec2 to ) {
        frame( release_at( to ) );
        settle();
    };

    // C を A の上の端へ: A の前。線が見える
    start_drag( c );
    frame( held_at( edge( a, 0.1f ) ) );
    frame( held_at( edge( a, 0.1f ) ) );
    REQUIRE( panel->drop_spot_now() );
    CHECK( ( *panel->drop_spot_now() == editor::drop_spot{ a, editor::drop_place::before } ) );
    CHECK_FALSE( shell->doc().has_class( panel->drop_line(), "tree-hidden" ) );
    finish( edge( a, 0.1f ) );
    CHECK( names() == std::vector<std::string>{ "P", "  C", "  A", "  B", "R" } );
    CHECK( shell->doc().has_class( panel->drop_line(), "tree-hidden" ) );

    // C を B の下の端へ: 最後(同じ親)
    start_drag( c );
    frame( held_at( edge( b, 0.9f ) ) );
    frame( held_at( edge( b, 0.9f ) ) );
    CHECK( ( *panel->drop_spot_now() == editor::drop_spot{ b, editor::drop_place::after } ) );
    finish( edge( b, 0.9f ) );
    CHECK( names() == std::vector<std::string>{ "P", "  A", "  B", "  C", "R" } );

    // R(ルート)を B の上の端へ: 別の親から B の前へ
    start_drag( r );
    frame( held_at( edge( b, 0.1f ) ) );
    frame( held_at( edge( b, 0.1f ) ) );
    finish( edge( b, 0.1f ) );
    CHECK( names() == std::vector<std::string>{ "P", "  A", "  R", "  B", "  C" } );

    // 開いている P の下の端: 最初の子の前。P(ルート)の上の端: ルートの並びで P の前
    start_drag( c );
    frame( held_at( edge( p, 0.9f ) ) );
    frame( held_at( edge( p, 0.9f ) ) );
    CHECK( ( *panel->drop_spot_now() == editor::drop_spot{ a, editor::drop_place::before } ) );
    frame( held_at( edge( p, 0.1f ) ) );
    frame( held_at( edge( p, 0.1f ) ) );
    CHECK( ( *panel->drop_spot_now() == editor::drop_spot{ p, editor::drop_place::before } ) );
    frame( held_at( edge( p, 0.9f ) ) );
    frame( held_at( edge( p, 0.9f ) ) );
    finish( edge( p, 0.9f ) );
    CHECK( names() == std::vector<std::string>{ "P", "  C", "  A", "  R", "  B" } );

    // 自分の横には落とせない
    start_drag( a );
    frame( held_at( edge( a, 0.9f ) ) );
    frame( held_at( edge( a, 0.9f ) ) );
    CHECK_FALSE( panel->drop_spot_now() );
    finish( edge( a, 0.9f ) );
    CHECK( names() == std::vector<std::string>{ "P", "  C", "  A", "  R", "  B" } );
}

TEST_CASE_FIXTURE( hierarchy_fixture, "hierarchy_panel: Ctrl+D とメニューの「複製」で、子ごと元の直後にコピーして選ぶ。入力中は複製しない" )
{
    const entt::entity p = make( "P" );
    const entt::entity a = make( "箱", p );
    make( "A1", a );
    make( "床", p );
    panel->set_expanded( p, true );
    settle();
    click( row_point( a ) );
    REQUIRE( panel->active() );

    platform::input_state ctrl_d = with_key( at( glm::vec2( -10.0f ) ), platform::key::d );
    ctrl_d.keys_down.set( static_cast<u8>( platform::key::control ) );
    ctrl_d.text_events.back().control = true;
    frame( ctrl_d );
    settle();
    CHECK( names() == std::vector<std::string>{ "P", "  箱", "  箱 (1)", "  床" } );
    const entt::entity copy = selected.entity();
    CHECK( editor::entity_label( registry, copy ) == "箱 (1)" );
    CHECK( ( registry.get<scene::hierarchy>( copy ).first_child() != entt::null ) );

    // メニュー(子を作成・区切り・切り取り・コピー・貼り付け・子として貼り付け・区切り・複製)
    frame( right_click_at( row_point( a ) ) );
    settle();
    REQUIRE( panel->menu().is_open() );
    frame( click_at( center( panel->menu().doc().bounds( panel->menu().row( 0, 7 ) ) ) ) );
    settle();
    CHECK( names() == std::vector<std::string>{ "P", "  箱", "  箱 (2)", "  箱 (1)", "  床" } );

    // 名前を入力している間は Ctrl+D をフィールドに渡す
    panel->search().set_text( "" );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::f2 ) );
    REQUIRE( panel->renaming() );
    frame( ctrl_d );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::escape ) );
    settle();
    CHECK( panel->rows().size() == 5 );
}

TEST_CASE_FIXTURE( hierarchy_fixture, "hierarchy_panel: ルートも並べ替えられる。子をルートの間に出し、ルートを子の間に入れる" )
{
    const entt::entity a = make( "A" );
    const entt::entity b = make( "B" );
    const entt::entity c = make( "C" );
    const entt::entity c1 = make( "C1", c );
    panel->set_expanded( c, true );
    settle();
    const auto edge = [ & ]( entt::entity e, float t ) {
        const ui::rect box = row_box( e );
        return glm::vec2( box.min.x + 60.0f, box.min.y + box.height() * t );
    };
    const auto drag = [ & ]( entt::entity from, glm::vec2 to ) {
        const glm::vec2 start = row_point( from );
        frame( press_at( start ) );
        frame( held_at( start + glm::vec2( 0.0f, 8.0f ) ) );
        frame( held_at( to ) );
        frame( held_at( to ) );
        frame( release_at( to ) );
        settle();
    };
    drag( c, edge( a, 0.1f ) );   // C(子ごと)を A の前へ
    CHECK( names() == std::vector<std::string>{ "C", "  C1", "A", "B" } );
    drag( c, edge( b, 0.9f ) );   // 最後へ(開いていない B の下)
    CHECK( names() == std::vector<std::string>{ "A", "B", "C", "  C1" } );
    drag( c1, edge( a, 0.9f ) );   // 子をルートの A と B の間へ
    CHECK( names() == std::vector<std::string>{ "A", "C1", "B", "C" } );
    CHECK( ( scene::parent_of( registry, c1 ) == entt::null ) );
    drag( a, edge( b, 0.5f ) );    // 真ん中: 子に
    CHECK( names() == std::vector<std::string>{ "C1", "B", "  A", "C" } );

    // ルートの複製は元の直後
    selected.select( c1 );   // (直前のドラッグで押したばかりなので、クリックするとダブルクリックになる)
    settle();
    platform::input_state ctrl_d = with_key( at( glm::vec2( -10.0f ) ), platform::key::d );
    ctrl_d.keys_down.set( static_cast<u8>( platform::key::control ) );
    ctrl_d.text_events.back().control = true;
    REQUIRE( ( selected.entity() == c1 ) );
    REQUIRE( panel->active() );
    frame( ctrl_d );
    settle();
    CHECK( names() == std::vector<std::string>{ "C1", "C1 (1)", "B", "  A", "C" } );
}

TEST_CASE_FIXTURE( hierarchy_fixture, "hierarchy_panel: ほかのパネルからのドラッグはマークを出し、離した所(子・兄弟の間・ルートの最後)に入れる" )
{
    const entt::entity a = make( "A" );
    const entt::entity b = make( "B" );
    const entt::entity b1 = make( "B1", b );
    panel->set_expanded( b, true );
    settle();
    const auto edge = [ & ]( entt::entity e, float t ) {
        const ui::rect box = row_box( e );
        return glm::vec2( box.min.x + 60.0f, box.min.y + box.height() * t );
    };
    const auto made = [ & ]( const char* name ) {
        const entt::entity e = registry.create();
        registry.emplace<scene::entity_name>( e, name );
        registry.emplace<scene::transform>( e, scene::transform{ .position = glm::vec3( 1.0f, 2.0f, 3.0f ) } );
        return e;
    };

    // アセットのパネルから置けるもの(プレハブ・メッシュ)をドラッグしている間(frame.drag)は、カーソルの所に落とす所を出す
    const asset::asset_entry prefab{ .type = std::string( scene::scene_document::asset_type ) };
    external.asset = &prefab;
    frame( at( row_point( a ) ) );
    frame( at( row_point( a ) ) );
    REQUIRE( panel->drop_spot_now() );
    CHECK( ( *panel->drop_spot_now() == editor::drop_spot{ a, editor::drop_place::inside } ) );
    const asset::asset_entry mesh{ .type = "mesh" };
    external.asset = &mesh;   // メッシュ(モデル)も置ける
    frame( at( row_point( a ) ) );
    frame( at( row_point( a ) ) );
    CHECK( panel->drop_spot_now() );
    const asset::asset_entry texture{ .type = "texture" };
    external.asset = &texture;   // 置けないものは出さない
    frame( at( row_point( a ) ) );
    frame( at( row_point( a ) ) );
    CHECK_FALSE( panel->drop_spot_now() );
    external.asset = nullptr;
    settle();
    CHECK_FALSE( panel->drop_spot_now() );

    const entt::entity x = made( "X" );
    CHECK( panel->place_external( x, row_point( a ), selected ) );   // A の子
    settle();
    CHECK( ( scene::parent_of( registry, x ) == a ) );
    CHECK( registry.get<scene::transform>( x ).position == glm::vec3( 1.0f, 2.0f, 3.0f ) );   // ローカルはそのまま
    CHECK( ( selected.entity() == x ) );

    const entt::entity y = made( "Y" );
    CHECK( panel->place_external( y, edge( b1, 0.1f ), selected ) );   // B1 の前
    settle();
    CHECK( ( scene::child_at( registry, b, 0 ) == y ) );

    const entt::entity z = made( "Z" );
    CHECK( panel->place_external( z, empty_point(), selected ) );   // ルートの最後
    settle();
    CHECK( ( scene::roots( registry ).back() == z ) );

    const entt::entity w = made( "W" );
    CHECK_FALSE( panel->place_external( w, glm::vec2( -50.0f ), selected ) );   // パネルの外
}

TEST_CASE_FIXTURE( hierarchy_fixture, "hierarchy_panel: Ctrl+クリックで足し、Shift+クリックと Shift+↓ で範囲。まとめて消す・複製する・ドラッグする" )
{
    const entt::entity p = make( "P" );
    const entt::entity a = make( "A", p );
    const entt::entity b = make( "B", p );
    const entt::entity c = make( "C", p );
    const entt::entity d = make( "D", p );
    const entt::entity q = make( "Q" );
    panel->set_expanded( p, true );
    settle();
    const auto with = [ & ]( platform::input_state s, platform::key k ) {
        s.keys_down.set( static_cast<u8>( k ) );
        return s;
    };
    const auto wait = [ & ] {
        for( int i = 0; i < 40; ++i )
        {
            frame();   // ダブルクリックにしない
        }
    };
    click( row_point( a ) );
    wait();
    frame( with( click_at( row_point( c ) ), platform::key::control ) );
    settle();
    CHECK( selected.size() == 2 );
    CHECK( ( selected.entity() == c ) );
    CHECK( shell->doc().has_class( panel->list().node_of( *panel->row_of( a ) ), "selected" ) );
    CHECK( shell->doc().has_class( panel->list().node_of( *panel->row_of( c ) ), "primary" ) );
    wait();
    frame( with( click_at( row_point( a ) ), platform::key::shift ) );   // 起点(C)から A まで
    settle();
    CHECK( selected.size() == 3 );
    CHECK( selected.contains( b ) );
    wait();
    click( row_point( b ) );   // 普通に押すと 1 つ
    CHECK( selected.size() == 1 );
    platform::input_state down = with_key( at( glm::vec2( -10.0f ) ), platform::key::down );
    down.keys_down.set( static_cast<u8>( platform::key::shift ) );
    down.text_events.back().shift = true;
    frame( down );
    frame( down );
    settle();
    CHECK( selected.size() == 3 );   // B C D
    CHECK( ( selected.entity() == d ) );

    // まとめて複製(それぞれの直後)、選びはコピーしたもの
    platform::input_state ctrl_d = with_key( at( glm::vec2( -10.0f ) ), platform::key::d );
    ctrl_d.keys_down.set( static_cast<u8>( platform::key::control ) );
    ctrl_d.text_events.back().control = true;
    frame( ctrl_d );
    settle();
    CHECK( names() == std::vector<std::string>{ "P", "  A", "  B", "  B (1)", "  C", "  C (1)", "  D", "  D (1)", "Q" } );
    CHECK( selected.size() == 3 );
    CHECK( editor::entity_label( registry, selected.entity() ) == "D (1)" );

    // まとめて消す
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::delete_key ) );
    settle();
    CHECK( names() == std::vector<std::string>{ "P", "  A", "  B", "  C", "  D", "Q" } );
    CHECK( selected.empty() );

    // A と C を選んで Q の子へドラッグ(並びの順を保つ)
    wait();
    click( row_point( a ) );
    wait();
    frame( with( click_at( row_point( c ) ), platform::key::control ) );
    settle();
    wait();
    const glm::vec2 start = row_point( c );
    frame( press_at( start ) );
    frame( held_at( start + glm::vec2( 0.0f, 8.0f ) ) );
    frame( held_at( row_point( q ) ) );
    frame( held_at( row_point( q ) ) );
    frame( release_at( row_point( q ) ) );
    settle();
    CHECK( ( scene::parent_of( registry, a ) == q ) );
    CHECK( ( scene::parent_of( registry, c ) == q ) );
    CHECK( ( scene::child_at( registry, q, 0 ) == a ) );
    CHECK( ( scene::child_at( registry, q, 1 ) == c ) );
    CHECK( selected.size() == 2 );   // 選びはそのまま

    // 右クリックは選んでいる行なら選びを保つ
    frame( right_click_at( row_point( a ) ) );
    settle();
    CHECK( selected.size() == 2 );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::escape ) );
    settle();
    (void)b;
}

TEST_CASE_FIXTURE( hierarchy_fixture, "hierarchy_panel: Ctrl+C / Ctrl+V は選んだものの直後に、Ctrl+Shift+V は子に、選んでいなければルートの最後に貼る。Ctrl+X は消す" )
{
    const entt::entity p = make( "P" );
    const entt::entity a = make( "A", p );
    make( "A1", a );
    make( "B", p );
    const entt::entity q = make( "Q" );
    panel->set_expanded( p, true );
    settle();
    const auto ctrl = [ & ]( platform::key k, bool shift = false ) {
        platform::input_state s = with_key( at( glm::vec2( -10.0f ) ), k );
        s.keys_down.set( static_cast<u8>( platform::key::control ) );
        s.text_events.back().control = true;
        s.text_events.back().shift = shift;
        frame( s );
        settle();
    };
    click( row_point( a ) );
    ctrl( platform::key::c );
    CHECK( clipboard.value.find( "\"A1\"" ) != std::string::npos );   // 子ごと

    ctrl( platform::key::v );   // A の直後(名前はそのまま)
    CHECK( names() == std::vector<std::string>{ "P", "  A", "  A", "  B", "Q" } );
    const entt::entity pasted = selected.entity();
    CHECK( ( pasted != a ) );
    CHECK( ( scene::parent_of( registry, pasted ) == p ) );
    CHECK( ( scene::child_at( registry, pasted, 0 ) != entt::null ) );

    selected.select( q );
    settle();
    ctrl( platform::key::v, true );   // Q の子
    CHECK( ( scene::parent_of( registry, selected.entity() ) == q ) );

    selected.clear();
    settle();
    ctrl( platform::key::v );   // ルートの最後
    CHECK( ( scene::roots( registry ).back() == selected.entity() ) );

    // 切り取り: コピーして消す。貼れば戻る
    selected.select( q );
    settle();
    ctrl( platform::key::x );
    CHECK_FALSE( registry.valid( q ) );
    CHECK( clipboard.value.find( "\"Q\"" ) != std::string::npos );

    // 読めない文字は貼らない
    clipboard.value = "これはシーンではない";
    const std::size_t before = std::as_const( registry ).storage<entt::entity>()->free_list();
    selected.clear();
    CHECK_FALSE( panel->paste( selected, false ) );
    CHECK( std::as_const( registry ).storage<entt::entity>()->free_list() == before );
}
