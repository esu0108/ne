// ui::world_panel / ui::world_ui: 3D 空間に置く UI の板(置き方、光線との交わり、入力の振り分け、描く板の集め方)。

#include "ne/core/math.h"
#include "support/read_file.h"
#include "ne/scene/components.h"
#include "ne/ui/document.h"
#include "ne/ui/font.h"
#include "ne/ui/font_library.h"
#include "ne/ui/interaction.h"
#include "ne/ui/text_field.h"
#include "ne/ui/world_ui.h"
#include "support/pointer_input.h"

#include <doctest/doctest.h>

#include <entt/entity/registry.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <filesystem>
#include <optional>

using namespace ne;
using namespace ne::ui;
using namespace ne::test;

namespace
{
    constexpr glm::vec2 viewport( 1600.0f, 900.0f );

    world_camera camera_at( glm::vec3 eye, glm::vec3 target = glm::vec3( 0.0f ), float scale = 1.0f )
    {
        const glm::mat4 view = glm::lookAt( eye, target, glm::vec3( 0.0f, 1.0f, 0.0f ) );
        const glm::mat4 projection = math::perspective_reversed_z( glm::radians( 60.0f ), viewport.x / viewport.y, 0.1f );
        return world_camera::from( view, projection, viewport, scale );
    }

    // ワールドの点 → 画面の物理ピクセル
    glm::vec2 project( const world_camera& c, glm::vec3 p )
    {
        const glm::vec4 clip = c.view_projection * glm::vec4( p, 1.0f );
        const glm::vec2 ndc = glm::vec2( clip ) / clip.w;
        return glm::vec2( ( ndc.x + 1.0f ) * 0.5f * c.viewport.x, ( 1.0f - ndc.y ) * 0.5f * c.viewport.y );
    }

    glm::vec3 to_world( const panel_placement& p, glm::vec2 point )
    {
        return glm::vec3( p.world * glm::vec4( point, 0.0f, 1.0f ) );
    }

    // 板1枚: 左上に 100 x 50 のボタンがある 400 x 200 の document
    struct panel_ui
    {
        text_system& text;
        document doc{ text };
        interaction input{ doc };
        node button;

        explicit panel_ui( text_system& t ) : text( t )
        {
            doc.edit_layout( doc.root() ).align_items = align::start;
            layout_style l;
            l.width = length::px( 100.0f );
            l.height = length::px( 50.0f );
            visual_style v;
            v.background.fill = color::white();
            v.focusable = true;
            button = doc.create( doc.root(), l, v );
            doc.update( glm::vec2( 400.0f, 200.0f ) );
        }
    };

    struct fixture
    {
        text_system text;
        entt::registry registry;
        world_ui world;
        world_camera camera = camera_at( glm::vec3( 0.0f, 0.0f, 5.0f ) );

        entt::entity add( panel_ui& panel_view, glm::vec3 position, world_panel panel = {} )
        {
            const entt::entity e = registry.create();
            registry.emplace<scene::transform>( e, scene::transform{ .position = position } );
            panel.doc = &panel_view.doc;
            panel.input = &panel_view.input;
            panel.size = glm::vec2( 400.0f, 200.0f );
            panel.pixel_size = 0.005f;   // 2m x 1m
            registry.emplace<world_panel>( e, panel );
            return e;
        }

        panel_placement placement( entt::entity e ) const
        {
            return place_panel( registry.get<world_panel>( e ), registry.get<scene::transform>( e ), camera );
        }

        // 板の点(document の座標)が画面に映る位置
        glm::vec2 screen_of( entt::entity e, glm::vec2 point ) const { return project( camera, to_world( placement( e ), point ) ); }

        void step( const platform::input_state& input, bool pointer_available = true, float blocking = std::numeric_limits<float>::infinity() )
        {
            world.process( registry, camera, { .input = input, .delta_time = 1.0f / 60.0f, .pointer_available = pointer_available, .blocking_distance = blocking } );
            world_ui_frame frame;
            world.update( registry, camera, 1.0f / 60.0f, frame );
        }
    };
}

TEST_CASE( "world_camera: 画面の真ん中の光線は視線の向き、pixel_size_at は投影した 1 ピクセルの大きさ" )
{
    const world_camera c = camera_at( glm::vec3( 1.0f, 2.0f, 5.0f ), glm::vec3( 1.0f, 2.0f, 0.0f ) );
    const ray center = c.ray_at( viewport * 0.5f );
    CHECK( glm::dot( center.direction, c.forward ) == doctest::Approx( 1.0f ).epsilon( 1e-5 ) );
    CHECK( glm::length( center.origin - c.position ) < 0.2f );   // 近平面の上

    // 距離 10 で 1 ピクセルの幅の線分は、画面で 1 ピクセルに映る
    const float size = c.pixel_size_at( 10.0f );
    const glm::vec3 p = c.position + c.forward * 10.0f;
    CHECK( glm::length( project( c, p + c.right * size ) - project( c, p ) ) == doctest::Approx( 1.0f ).epsilon( 1e-3 ) );

    // 画面の点を通る光線は、その点に映る
    const ray r = c.ray_at( glm::vec2( 300.0f, 700.0f ) );
    const glm::vec2 back = project( c, r.origin + r.direction * 7.0f );
    CHECK( back.x == doctest::Approx( 300.0f ).epsilon( 1e-3 ) );
    CHECK( back.y == doctest::Approx( 700.0f ).epsilon( 1e-3 ) );
}

TEST_CASE( "place_panel: world は pixel_size メートル、pivot が transform の位置、x は右・y は下" )
{
    const world_camera c = camera_at( glm::vec3( 0.0f, 0.0f, 5.0f ) );
    world_panel panel{ .size = glm::vec2( 400.0f, 200.0f ), .pixel_size = 0.005f, .resolution = 2.0f };
    const scene::transform t{ .position = glm::vec3( 1.0f, 2.0f, 0.0f ) };
    const panel_placement p = place_panel( panel, t, c );
    CHECK( p.scale == 2.0f );
    CHECK( p.size == glm::vec2( 800.0f, 400.0f ) );   // document の物理ピクセル
    const glm::vec3 center = to_world( p, p.size * 0.5f );
    CHECK( glm::length( center - t.position ) < 1e-5f );
    const glm::vec3 top_left = to_world( p, glm::vec2( 0.0f ) );
    const glm::vec3 bottom_right = to_world( p, p.size );
    CHECK( top_left.x == doctest::Approx( 0.0f ) );   // 幅 2m
    CHECK( top_left.y == doctest::Approx( 2.5f ) );   // 高さ 1m、上が +y
    CHECK( bottom_right.x == doctest::Approx( 2.0f ) );
    CHECK( bottom_right.y == doctest::Approx( 1.5f ) );

    // 向きは transform の回転(表は +Z)
    const scene::transform turned{ .rotation = glm::angleAxis( glm::radians( 90.0f ), glm::vec3( 0.0f, 1.0f, 0.0f ) ) };
    const panel_placement q = place_panel( panel, turned, c );
    const glm::vec3 right = to_world( q, glm::vec2( 1.0f, 0.0f ) ) - to_world( q, glm::vec2( 0.0f ) );
    CHECK( right.z == doctest::Approx( -0.0025f ) );   // +X を Y 軸まわりに 90° 回すと -Z
}

TEST_CASE( "place_panel: billboard はカメラと平行、screen は距離によらず画面の論理ピクセルの大きさ" )
{
    const world_camera c = camera_at( glm::vec3( 6.0f, 3.0f, 8.0f ), glm::vec3( 0.0f ), 1.25f );
    world_panel panel{ .size = glm::vec2( 120.0f, 30.0f ), .facing = panel_facing::billboard, .sizing = panel_sizing::screen };
    for( const glm::vec3 position : { glm::vec3( 0.0f ), glm::vec3( -3.0f, 1.0f, -10.0f ), glm::vec3( 1.0f, -1.0f, -30.0f ) } )
    {
        const panel_placement p = place_panel( panel, { .position = position }, c );
        CHECK( p.scale == 1.25f );
        const glm::vec3 x = to_world( p, glm::vec2( 1.0f, 0.0f ) ) - to_world( p, glm::vec2( 0.0f ) );
        const glm::vec3 y = to_world( p, glm::vec2( 0.0f, 1.0f ) ) - to_world( p, glm::vec2( 0.0f ) );
        CHECK( std::abs( glm::dot( glm::normalize( x ), c.forward ) ) < 1e-4f );   // 画面と平行
        CHECK( glm::dot( glm::normalize( y ), c.up ) == doctest::Approx( -1.0f ) );
        // 板の幅は画面で 120 × 1.25 = 150 ピクセル(真ん中の高さで測る)
        const float width = glm::length( project( c, to_world( p, glm::vec2( p.size.x, p.size.y * 0.5f ) ) ) -
                                         project( c, to_world( p, glm::vec2( 0.0f, p.size.y * 0.5f ) ) ) );
        CHECK( width == doctest::Approx( 150.0f ).epsilon( 0.02 ) );
    }
}

TEST_CASE( "intersect_panel / panel_in_view: 交わる点・距離・四角の外、平行と後ろ、視錐台の外" )
{
    const world_camera c = camera_at( glm::vec3( 0.0f, 0.0f, 5.0f ) );
    const world_panel panel{ .size = glm::vec2( 400.0f, 200.0f ), .pixel_size = 0.005f };
    const panel_placement p = place_panel( panel, {}, c );

    const std::optional<panel_hit> center = intersect_panel( p, c.ray_at( viewport * 0.5f ) );
    REQUIRE( center );
    CHECK( center->inside );
    CHECK( center->point.x == doctest::Approx( 200.0f ).epsilon( 1e-3 ) );
    CHECK( center->point.y == doctest::Approx( 100.0f ).epsilon( 1e-3 ) );
    CHECK( center->distance == doctest::Approx( 4.9f ).epsilon( 0.01 ) );   // 近平面(0.1)から

    // 板の左上 (10, 10) に映る画面の点の光線は、そこに当たる
    const std::optional<panel_hit> corner = intersect_panel( p, c.ray_at( project( c, to_world( p, glm::vec2( 10.0f ) ) ) ) );
    REQUIRE( corner );
    CHECK( corner->point.x == doctest::Approx( 10.0f ).epsilon( 1e-2 ) );
    CHECK( corner->point.y == doctest::Approx( 10.0f ).epsilon( 1e-2 ) );

    CHECK_FALSE( intersect_panel( p, c.ray_at( glm::vec2( 5.0f, 5.0f ) ) )->inside );   // 画面の隅は板の外
    CHECK_FALSE( intersect_panel( p, { .origin = glm::vec3( 0.0f, 0.0f, 5.0f ), .direction = glm::vec3( 1.0f, 0.0f, 0.0f ) } ) );   // 平行
    CHECK_FALSE( intersect_panel( p, { .origin = glm::vec3( 0.0f, 0.0f, 5.0f ), .direction = glm::vec3( 0.0f, 0.0f, 1.0f ) } ) );  // 後ろ

    CHECK( panel_in_view( p, c ) );
    CHECK_FALSE( panel_in_view( place_panel( panel, { .position = glm::vec3( 0.0f, 0.0f, 20.0f ) }, c ), c ) );    // カメラの後ろ
    CHECK_FALSE( panel_in_view( place_panel( panel, { .position = glm::vec3( 100.0f, 0.0f, 0.0f ) }, c ), c ) );   // 右の外
}

TEST_CASE_FIXTURE( fixture, "world_ui: 光線が一番近くで当たった板にポインタを渡し、クリックが板の要素に届く" )
{
    panel_ui front( text );
    panel_ui back( text );
    const entt::entity a = add( front, glm::vec3( 0.0f ) );
    const entt::entity b = add( back, glm::vec3( 0.0f, 0.0f, -1.0f ) );   // a の後ろ(同じ所に映る)

    const glm::vec2 button = screen_of( a, glm::vec2( 50.0f, 25.0f ) );
    step( at( button ) );
    CHECK( ( world.hovered() == a ) );
    CHECK( world.wants_pointer() );
    CHECK( front.input.hovered( front.button ) );
    CHECK_FALSE( back.input.hover_target().valid() );

    step( click_at( button ) );
    CHECK( front.input.clicked( front.button ) );
    CHECK( ( world.focused() == a ) );   // 押した板にキーボードを渡す
    CHECK( front.input.focused( front.button ) );

    // 手前に物がある(blocking_distance が板より近い)なら当てない
    step( at( button ), true, 2.0f );
    CHECK( ( world.hovered() == entt::null ) );
    CHECK_FALSE( front.input.hover_target().valid() );

    // 画面の UI がポインタを使っている
    step( at( button ), false );
    CHECK( ( world.hovered() == entt::null ) );

    // 板の無い所を押すと、どの板にもキーボードを渡さない(板の中のフォーカスも外す)
    step( click_at( glm::vec2( 5.0f, 5.0f ) ) );
    CHECK( ( world.focused() == entt::null ) );
    CHECK_FALSE( front.input.focus().valid() );

    // 手前の板を隠すと、後ろの板に当たる
    registry.get<world_panel>( a ).visible = false;
    step( at( button ) );
    CHECK( ( world.hovered() == b ) );
    (void)b;
}

TEST_CASE_FIXTURE( fixture, "world_ui: 押したままなら、板の外へ出ても離すまでその板に渡す" )
{
    panel_ui panel_view( text );
    const entt::entity a = add( panel_view, glm::vec3( 0.0f ) );
    const glm::vec2 button = screen_of( a, glm::vec2( 50.0f, 25.0f ) );
    step( press_at( button ) );
    CHECK( panel_view.input.pressed( panel_view.button ) );
    step( held_at( glm::vec2( 5.0f, 5.0f ) ) );   // 板の外
    CHECK( ( world.hovered() == a ) );
    CHECK( panel_view.input.capturing() );
    step( release_at( glm::vec2( 5.0f, 5.0f ) ) );
    CHECK_FALSE( panel_view.input.capturing() );
    CHECK_FALSE( panel_view.input.clicked( panel_view.button ) );   // 外で離した
    step( at( glm::vec2( 5.0f, 5.0f ) ) );
    CHECK( ( world.hovered() == entt::null ) );
}

TEST_CASE_FIXTURE( fixture, "world_ui: キーボードはキーボードを渡す板だけ、max_distance より遠い板には渡さない" )
{
    panel_ui left( text );
    panel_ui right( text );
    const entt::entity a = add( left, glm::vec3( -1.5f, 0.0f, 0.0f ) );
    const entt::entity b = add( right, glm::vec3( 1.5f, 0.0f, 0.0f ) );
    step( click_at( screen_of( a, glm::vec2( 50.0f, 25.0f ) ) ) );
    REQUIRE( ( world.focused() == a ) );
    left.input.set_focus( {} );
    right.input.set_focus( {} );

    // Tab は a だけに届く
    platform::input_state tab;
    tab.keys_pressed.set( static_cast<u8>( platform::key::tab ) );
    tab.keys_down.set( static_cast<u8>( platform::key::tab ) );
    step( tab );
    CHECK( left.input.focus() == left.button );
    CHECK_FALSE( right.input.focus().valid() );

    registry.get<world_panel>( b ).max_distance = 1.0f;
    step( at( screen_of( b, glm::vec2( 50.0f, 25.0f ) ) ) );
    CHECK( ( world.hovered() == entt::null ) );
}

TEST_CASE_FIXTURE( fixture, "world_ui::update: 見える板だけ並べて描き、板の大きさと倍率で document を並べる" )
{
    panel_ui a_ui( text );
    panel_ui b_ui( text );
    panel_ui hidden_ui( text );
    add( a_ui, glm::vec3( 0.0f ), { .resolution = 2.0f } );
    add( b_ui, glm::vec3( 0.0f, 0.0f, 20.0f ) );   // カメラの後ろ
    const entt::entity h = add( hidden_ui, glm::vec3( 0.0f, 0.0f, -2.0f ) );
    registry.get<world_panel>( h ).visible = false;

    world_ui_frame frame;
    world.update( registry, camera, 0.0f, frame );
    REQUIRE( frame.panels().size() == 1 );
    const ui::world_ui_panel& panel = frame.panels()[ 0 ];
    CHECK( panel.size == glm::vec2( 800.0f, 400.0f ) );
    CHECK( a_ui.doc.scale() == 2.0f );
    REQUIRE( panel.list );
    CHECK_FALSE( panel.list->empty() );   // ボタンの背景
    CHECK( panel.list->primitives()[ 0 ].rect.z == doctest::Approx( 200.0f ) );   // 幅 100 × 倍率 2

    // 使い回す(前のフレームの板は消える)
    registry.get<world_panel>( h ).visible = true;
    world.update( registry, camera, 0.0f, frame );
    CHECK( frame.panels().size() == 2 );
    world.update( registry, camera_at( glm::vec3( 0.0f, 0.0f, -50.0f ), glm::vec3( 0.0f, 0.0f, -100.0f ) ), 0.0f, frame );
    CHECK( frame.panels().empty() );
}

namespace
{
    const font& field_font()
    {
        static std::optional<font> f = [] {
            const std::vector<std::byte> bytes = ne::test::read_file( std::filesystem::path( NE_TEST_ASSETS ) / "fonts/NotoSansJP.ttf" );
            auto loaded = font::from_font_file( bytes, { .weight = 400.0f } );
            REQUIRE( loaded.has_value() );
            return std::optional<font>( std::move( loaded.value() ) );
        }();
        return *f;
    }

    struct memory_clipboard final : clipboard
    {
        std::string value;
        std::string text() override { return value; }
        void set_text( std::string_view utf8 ) override { value.assign( utf8 ); }
    };

    // 板1枚: 左上に 300 x 40 の入力フィールドがある 400 x 200 の document
    struct field_ui
    {
        text_system& text;
        font_library fonts;
        document doc{ text };
        interaction input{ doc };
        std::optional<text_field> field;

        field_ui( text_system& t, clipboard& board ) : text( t )
        {
            fonts.add( "body", field_font() );
            doc.set_fonts( fonts );
            doc.edit_layout( doc.root() ).align_items = align::start;
            layout_style box;
            box.width = length::px( 300.0f );
            box.height = length::px( 40.0f );
            box.padding = edges::all( 6.0f );
            field.emplace( doc, input, doc.root(), text_field_options{ .text = { .size = 20.0f }, .board = &board }, box );
            doc.update( glm::vec2( 400.0f, 200.0f ) );
        }
    };

    struct field_fixture : fixture
    {
        memory_clipboard board;
        world_ui_frame frame;

        entt::entity add_field( field_ui& field_view, glm::vec3 position, glm::quat rotation = glm::quat( 1.0f, 0.0f, 0.0f, 0.0f ) )
        {
            const entt::entity e = add( field_view, position );
            registry.get<scene::transform>( e ).rotation = rotation;
            registry.get<world_panel>( e ).text_fields = { &*field_view.field };
            return e;
        }

        entt::entity add( field_ui& field_view, glm::vec3 position )
        {
            const entt::entity e = registry.create();
            registry.emplace<scene::transform>( e, scene::transform{ .position = position } );
            registry.emplace<world_panel>( e, world_panel{ .doc = &field_view.doc, .input = &field_view.input, .size = glm::vec2( 400.0f, 200.0f ), .pixel_size = 0.005f } );
            return e;
        }

        void frame_step( const platform::input_state& input )
        {
            world.process( registry, camera, { .input = input, .delta_time = 1.0f / 60.0f } );
            world.update( registry, camera, 1.0f / 60.0f, frame );
        }

        // 入力フィールドの中の点(板の座標)
        static glm::vec2 inside_field() { return glm::vec2( 150.0f, 20.0f ); }
    };

    platform::input_state typed( std::string_view text )
    {
        platform::input_state s;
        s.text_events = { { .type = platform::text_event::kind::text, .text = std::string( text ) } };
        return s;
    }
}

TEST_CASE_FIXTURE( field_fixture, "world_ui: 板の入力フィールドは光線で押すとフォーカスし、文字・貼り付けが入り、キャレットを板に描く" )
{
    field_ui field_view( text, board );
    const entt::entity e = add_field( field_view, glm::vec3( 0.0f ) );
    frame_step( {} );
    CHECK_FALSE( world.wants_text_input() );
    const std::size_t idle = frame.panels()[ 0 ].list->primitives().size();

    frame_step( click_at( screen_of( e, inside_field() ) ) );
    CHECK( field_view.field->focused() );
    CHECK( world.wants_keyboard() );
    CHECK( world.wants_text_input() );
    frame_step( typed( "abc" ) );
    CHECK( field_view.field->text() == "abc" );
    REQUIRE( frame.panels().size() == 1 );
    CHECK( frame.panels()[ 0 ].list->primitives().size() > idle );   // 文字とキャレット

    board.value = "XY";
    platform::input_state paste;
    paste.text_events = { { .type = platform::text_event::kind::key, .pressed_key = platform::key::v, .control = true } };
    frame_step( paste );
    CHECK( field_view.field->text() == "abcXY" );

    // 何も無い所を押すと外れる
    frame_step( click_at( glm::vec2( 10.0f, 10.0f ) ) );
    CHECK_FALSE( field_view.field->focused() );
    CHECK_FALSE( world.wants_text_input() );
    frame_step( typed( "z" ) );
    CHECK( field_view.field->text() == "abcXY" );
}

TEST_CASE_FIXTURE( field_fixture, "world_ui::text_input_area: キャレットを画面へコピーした四角(正面・斜めの板)" )
{
    float angle = 0.0f;
    SUBCASE( "正面" ) {}
    SUBCASE( "斜め" ) { angle = 50.0f; }
    {
        field_ui field_view( text, board );
        const entt::entity e = add_field( field_view, glm::vec3( 0.3f, -0.2f, 0.0f ), glm::angleAxis( glm::radians( angle ), glm::vec3( 0.0f, 1.0f, 0.0f ) ) );
        frame_step( {} );
        frame_step( click_at( screen_of( e, inside_field() ) ) );
        frame_step( typed( "日本語" ) );
        REQUIRE( world.text_input_area() );
        const rect area = *world.text_input_area();
        const rect caret = field_view.field->caret_rect();
        const glm::vec2 top = screen_of( e, caret.min );
        const glm::vec2 bottom = screen_of( e, glm::vec2( caret.min.x, caret.max.y ) );
        CHECK( area.min.x <= std::min( top.x, bottom.x ) + 0.01f );
        CHECK( area.max.y >= std::max( top.y, bottom.y ) - 0.01f );
        CHECK( area.min.y == doctest::Approx( std::min( top.y, bottom.y ) ).epsilon( 1e-3 ) );
        CHECK( area.max.y - area.min.y > 5.0f );   // 字の高さほど
        CHECK( area.max.x - area.min.x < 10.0f );   // キャレットの幅ほど
    }
}

TEST_CASE_FIXTURE( field_fixture, "world_ui: 変換中にほかの板を押すと、元のフィールドに確定して committed_composition が立つ" )
{
    field_ui a_ui( text, board );
    field_ui b_ui( text, board );
    const entt::entity a = add_field( a_ui, glm::vec3( -1.2f, 0.0f, 0.0f ) );
    const entt::entity b = add_field( b_ui, glm::vec3( 1.2f, 0.0f, 0.0f ) );
    frame_step( {} );
    frame_step( click_at( screen_of( a, inside_field() ) ) );
    platform::input_state composing;
    composing.composition = { .text = "かな", .caret = 6 };
    frame_step( composing );
    CHECK( a_ui.field->composing() );
    CHECK_FALSE( world.committed_composition() );

    platform::input_state press = click_at( screen_of( b, inside_field() ) );
    press.composition = composing.composition;   // IME にはまだ残っている
    frame_step( press );
    CHECK( ( world.focused() == b ) );
    CHECK( a_ui.field->text() == "かな" );
    CHECK( world.committed_composition() );
    CHECK_FALSE( b_ui.field->composing() );   // 残った変換は使わない
    frame_step( {} );
    CHECK_FALSE( world.committed_composition() );
}
