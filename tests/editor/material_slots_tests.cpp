// インスペクタの mesh_renderer::materials(メッシュのサブメッシュの数だけのフィールド。engine/src/editor/inspector_fields.h の material_slots)と、
// メッシュを替えるとマテリアルの差し替えを外すこと(reflect::field_info::edited)

#include "editor/editor_shell.h"
#include "editor/inspector_panel.h"
#include "ne/editor/editor_texts.h"
#include "ne/job/job.h"
#include "ne/render/material_assets.h"
#include "ne/render/mesh_assets.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/components.h"
#include "support/fake_rhi.h"
#include "support/gpu_assets_fixture.h"
#include "support/pointer_input.h"
#include "support/test_assets.h"
#include "support/ui_input.h"

#include "ne/editor/asset_placement.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

using namespace ne;
using namespace ne::test;

namespace
{
    constexpr glm::vec2 viewport( 1200.0f, 1400.0f );

    glm::vec2 center( const ui::rect& r ) { return ( r.min + r.max ) * 0.5f; }

    std::span<const std::byte> bytes( std::string_view text ) { return std::as_bytes( std::span( text ) ); }

    struct slots_fixture : test::gpu_assets_fixture
    {
        slots_fixture()
        {
            const guid defaults[] = { guid{}, red };   // masked の既定は red
            folder.add_material_mesh( three_slots, defaults );   // スロット opaque・masked・double_sided
            folder.add_mesh( one_part, 1 );
            folder.add( red, "material", "red.nmat", bytes( "base_color = 1 0 0 1\n" ) );
            folder.add( blue, "material", "blue.nmat", bytes( "base_color = 0 0 1 1\n" ) );
            load();
            asset_lookup = editor::read_only_services( database );
            editor::add_editor_texts( texts );
            texts.set_language( "ja" );
            scene::register_components( components );
            components.types().asset_loader<render::gpu_mesh>( [ this ]( const guid& id ) { return meshes->load( id ); } );
            components.types().asset_loader<render::gpu_material>( [ this ]( const guid& id ) { return materials->load( id ); } );
            shell = std::make_unique<editor::editor_shell>( text, texts, std::filesystem::path() );
            panel = std::make_unique<editor::inspector_panel>( editor::inspector_panel_context{ .doc = shell->doc(),
                                                                                                .input = shell->input(),
                                                                                                .root = shell->root(),
                                                                                                .content = shell->panel_content( editor::panels::inspector ),
                                                                                                .texts = texts,
                                                                                                .registry = registry,
                                                                                                .components = components,
                                                                                                .assets = &asset_lookup } );
            entity = registry.create();
            registry.emplace<scene::transform>( entity );
            registry.emplace<scene::mesh_renderer>( entity, scene::mesh_renderer{ .mesh = meshes->load( three_slots ) } );
            load_meshes();
            selected.select( entity );
            settle();
        }
        ~slots_fixture() override
        {
            panel.reset();
            shell.reset();
            registry.clear();
        }

        // 読み込みはワーカーで進むので、終わるまで(長くても 5 秒)待つ
        void load_meshes()
        {
            const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds( 5 );
            while( renderer().mesh.state() == asset::asset_state::loading && std::chrono::steady_clock::now() < limit )
            {
                meshes->update();
                std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
            }
            REQUIRE( renderer().mesh.state() == asset::asset_state::ready );
        }
        scene::mesh_renderer& renderer() { return registry.get<scene::mesh_renderer>( entity ); }

        void frame( const platform::input_state& input = at( glm::vec2( -10.0f ) ) )
        {
            shell->begin_frame( input, 0.016f );
            panel->process( { .raw = input, .input = shell->layer_input(), .delta_time = 0.016f, .selected = selected, .drag = { .asset = drag_asset } } );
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
        // アセットのパネルからドラッグして n の上で離す
        void drop( const guid& id, ui::node n )
        {
            REQUIRE( n );
            drag_asset = database.find( id );
            REQUIRE( drag_asset != nullptr );
            frame( held_at( point( n ) ) );
            frame( release_at( point( n ) ) );
            drag_asset = nullptr;
            settle();
        }
        std::size_t slot_count() const
        {
            std::size_t n = 0;
            while( panel->slot_of( "materials", n ) != nullptr )
            {
                ++n;
            }
            return n;
        }

        const guid three_slots{ 6, 1 };
        const guid one_part{ 6, 2 };
        const guid red{ 6, 3 };
        const guid blue{ 6, 4 };
        editor::asset_services asset_lookup;
        ui::text_system text;
        editor::text_catalog texts;
        scene::component_registry components;
        entt::registry registry;
        entt::entity entity = entt::null;
        editor::selection selected;
        const asset::asset_entry* drag_asset = nullptr;
        std::unique_ptr<editor::editor_shell> shell;
        std::unique_ptr<editor::inspector_panel> panel;
    };
}

TEST_CASE_FIXTURE( slots_fixture, "material_slots: メッシュのマテリアルのスロットの数だけフィールドを出し(名前はフィールドの見出し)、増やせない。空のフィールドはメッシュの既定(無ければ既定のマテリアル)" )
{
    CHECK( slot_count() == 3 );
    CHECK_FALSE( panel->array_add( "materials" ) );   // ＋は無い
    CHECK_FALSE( panel->find_label( "[0]" ) );        // 配列の要素の行も無い
    const ui::node first = panel->slot_of( "materials", 0 )->box();
    const ui::node line = shell->doc().parent( first );
    CHECK( shell->doc().text( shell->doc().first_child( line ) ) == "opaque" );   // 見出しはスロットの名前
    const auto shown = [ & ]( std::size_t slot ) {
        const ui::node box = panel->slot_of( "materials", slot )->box();
        return std::string( shell->doc().text( shell->doc().next_sibling( shell->doc().first_child( box ) ) ) );
    };
    CHECK( shown( 0 ) == texts( "inspector.mesh_material" ) );   // メッシュに既定が無い
    CHECK( shown( 1 ) == std::format( "red.nmat({})", texts( "inspector.mesh_default" ) ) );   // メッシュの既定
    CHECK( shown( 2 ) == texts( "inspector.mesh_material" ) );
}

TEST_CASE_FIXTURE( slots_fixture, "material_slots: フィールドに入れるとその番号まで空で埋め、空にすると末尾の空を詰める" )
{
    drop( red, panel->slot_of( "materials", 2 )->box() );
    REQUIRE( renderer().materials.size() == 3 );
    CHECK_FALSE( renderer().materials[ 0 ].id() );
    CHECK_FALSE( renderer().materials[ 1 ].id() );
    CHECK( renderer().materials[ 2 ].id() == red );

    // 一覧から選ぶ(0 は「既定のマテリアル」)
    click( panel->slot_of( "materials", 0 )->box() );
    ui::context_menu* menu = panel->slot_of( "materials", 0 )->menu();
    REQUIRE( menu != nullptr );
    REQUIRE( menu->is_open() );
    frame( click_at( center( menu->doc().bounds( menu->row( 0, 2 ) ) ) ) );   // red・blue の順(GUID の順とは限らないので、入ったものを見る)
    settle();
    CHECK( renderer().materials[ 0 ].id() );

    click( panel->slot_of( "materials", 2 )->clear_box() );
    REQUIRE( renderer().materials.size() == 1 );   // 末尾の空を詰める
    click( panel->slot_of( "materials", 0 )->clear_box() );
    CHECK( renderer().materials.empty() );
    CHECK( slot_count() == 3 );
}

TEST_CASE_FIXTURE( slots_fixture, "material_slots: メッシュを替えるとマテリアルの差し替えを外し、フィールドの数が新しいメッシュに合う。メッシュが無ければフィールドは無い" )
{
    drop( blue, panel->slot_of( "materials", 1 )->box() );
    REQUIRE( renderer().materials.size() == 2 );

    drop( three_slots, panel->editor_of( "mesh" ) );   // 同じメッシュ: 直していない
    CHECK( renderer().materials.size() == 2 );

    drop( one_part, panel->editor_of( "mesh" ) );
    CHECK( renderer().materials.empty() );
    load_meshes();
    settle();
    CHECK( slot_count() == 1 );

    click( panel->clear_of( "mesh" ) );
    CHECK( slot_count() == 0 );
}

TEST_CASE_FIXTURE( slots_fixture, "place_asset: メッシュ(モデル)は名前・transform・mesh_renderer(マテリアルのフィールドは空)のエンティティ。置けない種類は無し" )
{
    const asset::asset_entry model{ .id = three_slots, .type = "mesh", .source = "models/box.gltf" };
    const std::optional<entt::entity> placed = editor::place_asset( registry, components, model );
    REQUIRE( placed );
    CHECK( registry.get<scene::entity_name>( *placed ).value == "box" );
    CHECK( registry.all_of<scene::transform>( *placed ) );
    const scene::mesh_renderer& mesh_renderer = registry.get<scene::mesh_renderer>( *placed );
    CHECK( mesh_renderer.mesh.id() == three_slots );
    CHECK( mesh_renderer.materials.empty() );
    const asset::asset_entry texture{ .id = red, .type = "texture", .source = "a.png" };
    CHECK_FALSE( editor::place_asset( registry, components, texture ) );
    CHECK( editor::is_placeable( &model ) );
    CHECK_FALSE( editor::is_placeable( &texture ) );
    CHECK_FALSE( editor::is_placeable( nullptr ) );
    const std::vector<const asset::asset_entry*> placeable = editor::placeable_assets( database );
    CHECK( placeable.size() == 2 );   // メッシュ 2 つ(マテリアルは置けない)
    CHECK( std::ranges::all_of( placeable, []( const asset::asset_entry* e ) { return e->type == "mesh"; } ) );
}
