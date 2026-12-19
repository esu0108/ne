// メッシュのタブ(engine/src/editor/mesh_document.h・mesh_inspection.h・mesh_preview_view.h・mesh_uv_view.h)

#include "editor/editor_pipeline.h"
#include "editor/editor_workspaces.h"
#include "editor/mesh_document.h"
#include "editor/mesh_edges.h"
#include "editor/mesh_info_panel.h"
#include "editor/mesh_settings_panel.h"
#include "editor/mesh_inspection.h"
#include "editor/mesh_preview_view.h"
#include "editor/mesh_uv_view.h"
#include "editor/view_target_pool.h"
#include "ne/app/input_focus.h"
#include "ne/asset/asset_database.h"
#include "ne/asset/meta_file.h"
#include "ne/editor/editor_texts.h"
#include "ne/editor/selection.h"
#include "ne/job/job.h"
#include "ne/render/material_assets.h"
#include "ne/scene/scene_file.h"
#include "support/editor_host_fixture.h"
#include "support/fake_rhi.h"
#include "support/gpu_assets_fixture.h"
#include "support/offscreen_frames.h"
#include "support/read_file.h"
#include "support/test_assets.h"
#include "support/wait.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <chrono>
#include <thread>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::test;

namespace
{
    guid id( u64 n ) { return guid{ 0, n }; }

    using test::read_text;

    std::vector<test_joint> three_joints()
    {
        return { { "root", -1, glm::vec3( 0.0f ) }, { "spine", 0, glm::vec3( 0.0f, 1.0f, 0.0f ) }, { "head", 1, glm::vec3( 0.0f, 0.5f, 0.0f ) } };
    }

    // メッシュのタブ: 元ファイル(cube.gltf の中身)と隣のメタファイル(GUID は model_id)、変換済みのフォルダ。
    // 変換済みのモデルは 1 つのメッシュ(model_id。中身は id( 1 ) として作ったファイル)
    const guid model_id = guid{ 0, 10 };
    struct mesh_fixture : editor_host_fixture
    {
        enum class kind
        {
            skinned_morph,   // スキンとブレンドシェイプのある三角形(スケルトンあり)
            lods,            // LOD 3 つ・サブメッシュ 2 つ
            floor,           // ライトマップの UV のある床
            slots,           // マテリアルのスロット 3 つ(opaque・masked・double_sided)。マテリアル id( 12 )(赤)
            none,            // 変換していない
        };

        explicit mesh_fixture( kind which = kind::skinned_morph, std::string_view meta_keys = "" )
            : editor_host_fixture( { .viewport = glm::vec2( 1000.0f, 700.0f ) } )
        {
            const std::filesystem::path cube = std::filesystem::path( NE_TEST_SOURCE_DIR ) / "tests" / "assets" / "models" / "cube.gltf";
            std::filesystem::copy_file( cube, file );
            std::ofstream( asset::meta_path_for( file ), std::ios::binary )
                << "# ne asset meta\nguid = " << model_id.to_string() << "\ntype = model\nscale = 2\n" << meta_keys;
            switch( which )
            {
            case kind::skinned_morph:
            {
                folder.add_morph_mesh( id( 1 ), id( 3 ), 3 );
                const std::vector<test_joint> joints = three_joints();
                folder.add( id( 3 ), "skeleton", "3.nskel", make_skeleton_file( id( 3 ), joints ) );
                break;
            }
            case kind::lods:
                folder.add_mesh( id( 1 ), 2, 3 );
                break;
            case kind::floor:
                folder.add_floor_mesh( id( 1 ), 1.0f, 0.0f, true );
                break;
            case kind::slots:
            {
                const guid defaults[] = { guid{}, id( 12 ) };   // masked(スロット 1)の既定
                folder.add_material_mesh( id( 1 ), defaults );
                folder.add_material( id( 12 ), "base_color = 1 0 0 1\n" );
                break;
            }
            case kind::none:
                folder.add_mesh( id( 9 ) );
                break;
            }
            folder.finish();
            database = asset::asset_database::load( folder.path() ).value();
            if( which == kind::none )
            {
                return;
            }
            database.add_or_replace( { .id = model_id, .type = "mesh", .path = database.find( id( 1 ) )->path, .source = "model.gltf" } );
        }
        ~mesh_fixture() override { document.reset(); }
        editor::editor_document* current_tab() override { return document.get(); }

        editor::mesh_document& open( render::material_assets* materials = nullptr )
        {
            document = std::make_unique<editor::mesh_document>( editor::mesh_document_desc{
                .host = host, .panel = "doc.1", .file = file, .assets = &database, .materials = materials, .saved = [ this ]( const std::filesystem::path& f ) {
                    saved = f;
                    requests.push_back( f );
                    return true;
                } } );
            frame();
            frame();
            return *document;
        }

        temp_folder files{ "mesh_document" };
        std::filesystem::path file = files / "model.gltf";
        asset_folder folder;
        asset::asset_database database;
        std::optional<std::filesystem::path> saved;
        std::vector<std::filesystem::path> requests;   // 変換を頼んだ順
        std::unique_ptr<editor::mesh_document> document;
    };

    struct lods_fixture : mesh_fixture
    {
        lods_fixture() : mesh_fixture( kind::lods ) {}
    };
    struct floor_fixture : mesh_fixture
    {
        floor_fixture() : mesh_fixture( kind::floor ) {}
    };
    struct uncooked_fixture : mesh_fixture
    {
        uncooked_fixture() : mesh_fixture( kind::none, "lightmap_uv = source\n" ) {}
    };
    // 変換済みのメッシュのスロット masked の既定が id( 12 )
    struct slots_fixture : mesh_fixture
    {
        slots_fixture() : mesh_fixture( kind::slots ) {}
        ~slots_fixture() { document.reset(); }   // マテリアルを持つタブを先に閉じる

        std::unique_ptr<job::scheduler> jobs = job::scheduler::create( { .worker_threads = 1 } ).value();
        std::unique_ptr<rhi::device> device = test::create_fake_device();
        render::texture_assets textures{ *device, database, *jobs };
        render::material_assets materials{ database, *jobs, textures };
    };
}

// --- mesh_inspection ---

TEST_CASE( "mesh_inspection: 数・バッファ・スキン・ブレンドシェイプ・ボーン(バインドポーズの位置)を読む" )
{
    const std::vector<test_joint> joints = three_joints();
    const std::vector<std::byte> skeleton = make_skeleton_file( id( 3 ), joints );
    auto inspected = editor::mesh_inspection::read( make_morph_mesh_file( id( 1 ), id( 3 ), 3 ), skeleton );
    REQUIRE( inspected );
    CHECK( inspected->vertex_count() == 3 );
    CHECK( inspected->triangle_count() == 1 );
    CHECK( inspected->uv_set_count() == 1 );
    CHECK_FALSE( inspected->lightmap_resolution() );
    REQUIRE( inspected->morphs().size() == 2 );
    CHECK( inspected->morphs()[ 0 ].name == "open" );
    CHECK( inspected->morphs()[ 0 ].vertices == 1 );
    CHECK( inspected->morphs()[ 1 ].default_weight == doctest::Approx( 0.5f ) );
    REQUIRE( inspected->skin() );
    CHECK( inspected->skin()->skeleton == id( 3 ) );
    CHECK( inspected->skin()->bone_count == 3 );
    CHECK( inspected->skin()->max_influences >= 1 );
    REQUIRE( inspected->bones().size() == 3 );
    CHECK( inspected->bones()[ 2 ].name == "head" );
    CHECK( inspected->bones()[ 2 ].depth == 2 );
    CHECK( inspected->bones()[ 2 ].skin == 2 );
    CHECK( inspected->bones()[ 2 ].position.y == doctest::Approx( 1.5f ) );
    CHECK( inspected->bone_of_skin( 1 ) == 1 );
    CHECK( inspected->bone_of_skin( 7 ) == -1 );
    CHECK( inspected->skeleton() == editor::skeleton_state::loaded );
    // バッファ: 位置・属性・インデックス・スキン・ブレンドシェイプ(マテリアルはメッシュに無い)
    CHECK( inspected->buffers().size() == 5 );
    CHECK( inspected->buffers()[ 0 ].kind == editor::mesh_buffer::positions );
    CHECK( inspected->buffers()[ 0 ].bytes == 3 * 12 );
    CHECK( inspected->buffers()[ 3 ].kind == editor::mesh_buffer::skin );
    REQUIRE( inspected->material_slots().size() == 1 );
    CHECK( inspected->material_slots()[ 0 ].empty() );
    CHECK( inspected->material_slot( 0 ) == 0 );
    CHECK( inspected->material_slot( 9 ) == 0 );   // 範囲の外は 1 つ目
    CHECK( inspected->vertex_stride() == 12 + 36 + 16 );

    scene::debug_draw lines;
    inspected->add_bones( lines, 2, glm::vec4( 1.0f ), glm::vec4( 1.0f, 0.0f, 0.0f, 1.0f ) );
    CHECK_FALSE( lines.take( 0.0f ).overlay.empty() );   // ボーンは隠れない線

    // スケルトンが無い・読めない
    auto without = editor::mesh_inspection::read( make_morph_mesh_file( id( 1 ), id( 3 ), 3 ) );
    REQUIRE( without );
    CHECK( without->bones().empty() );
    CHECK( without->skeleton() == editor::skeleton_state::missing );
    const std::vector<std::byte> broken( 16, std::byte{ 1 } );
    auto unreadable = editor::mesh_inspection::read( make_morph_mesh_file( id( 1 ), id( 3 ), 3 ), broken );
    REQUIRE( unreadable );
    CHECK( unreadable->skeleton() == editor::skeleton_state::unreadable );
    CHECK_FALSE( unreadable->skeleton_problem().empty() );
    CHECK( editor::mesh_inspection::read( make_mesh_file( id( 2 ) ) )->skeleton() == editor::skeleton_state::none );
    CHECK_FALSE( editor::mesh_inspection::read( broken ) );
}

TEST_CASE( "mesh_inspection: ワイヤーフレームは共有する辺を 1 本に、多ければ切る。UV の組と LOD のインデックス" )
{
    auto floor = editor::mesh_inspection::read( make_floor_mesh_file( id( 1 ), 1.0f, 0.0f, true ) );
    REQUIRE( floor );
    CHECK( floor->uv_set_count() == 2 );
    CHECK( floor->lightmap_resolution() == 64u );
    CHECK( floor->uvs( 0 ).size() == 4 );
    CHECK( floor->uvs( 1 ).size() == 4 );
    CHECK( floor->uvs( 2 ).empty() );
    scene::debug_draw lines;
    CHECK_FALSE( floor->add_wireframe( lines, 0, glm::vec4( 1.0f ), 100 ) );
    CHECK( lines.take( 0.0f ).depth_tested.size() == 5 * 2 );   // 三角形 2 つで辺は 5 本
    CHECK( floor->add_wireframe( lines, 0, glm::vec4( 1.0f ), 3 ) );
    CHECK( lines.take( 0.0f ).depth_tested.size() == 3 * 2 );

    auto lods = editor::mesh_inspection::read( make_mesh_file( id( 2 ), 2, 3 ) );
    REQUIRE( lods );
    REQUIRE( lods->lods().size() == 3 );
    CHECK( lods->lods()[ 2 ].error == doctest::Approx( 0.2f ) );
    CHECK( lods->lod_indices( 2, 1 ).size() == 3 );
    CHECK( lods->lod_indices( 3, 0 ).empty() );
    CHECK( lods->lod_indices( 0, 2 ).empty() );
}

// --- mesh_uv_view ---

TEST_CASE( "mesh_uv_view: 辺はサブメッシュごとに共有を 1 本に。ホイールはカーソルの下の UV を動かさず、全体で戻る" )
{
    ui::text_system text;
    ui::document doc{ text };
    ui::interaction input{ doc };
    ui::layout_style box;
    box.width = ui::length::px( 400.0f );
    box.height = ui::length::px( 400.0f );
    const ui::node parent = doc.create( doc.root(), box );
    editor::mesh_uv_view uv( doc, input, parent );
    doc.update( glm::vec2( 400.0f ), 1.0f, 0.016f );

    const std::vector<glm::vec2> uvs = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } };
    const std::vector<u32> quad = { 0, 1, 2, 0, 2, 3 };
    const std::vector<u32> other = { 0, 1, 2 };
    const std::vector<std::span<const u32>> parts = { quad, other };
    uv.set_geometry( uvs, parts );
    CHECK( uv.edge_count() == 5 + 3 );
    CHECK_FALSE( uv.truncated() );

    const ui::rect area = doc.content_bounds( uv.canvas() );
    const glm::vec2 cursor = area.min + glm::vec2( 100.0f, 120.0f );
    const glm::vec2 before = uv.to_uv( cursor, area );
    platform::input_state wheel = at( cursor );
    wheel.wheel = 2.0f;
    uv.process( wheel );
    CHECK( uv.zoom() > 1.0f );
    const glm::vec2 after = uv.to_uv( cursor, area );
    CHECK( after.x == doctest::Approx( before.x ) );
    CHECK( after.y == doctest::Approx( before.y ) );
    uv.fit();
    CHECK( uv.zoom() == 1.0f );
    CHECK( uv.to_screen( glm::vec2( 0.5f ), area ).x == doctest::Approx( ( area.min.x + area.max.x ) * 0.5f ) );
}

// --- mesh_preview_view ---

namespace
{
    struct preview_fixture : gpu_assets_fixture
    {
        preview_fixture()
        {
            folder.add_floor_mesh( floor_id, 1.0f );
            load();
            targets = std::make_unique<editor::view_target_pool>( *device, "preview" );
            preview = std::make_unique<editor::mesh_preview_view>( *targets, *meshes );
        }
        ~preview_fixture() override
        {
            preview.reset();
            targets.reset();
        }

        std::optional<app::offscreen_view> submit( glm::uvec2 size = glm::uvec2( 200, 150 ) )
        {
            const std::vector<app::offscreen_view> views = frames.next( [ & ]( app::frame_context& context ) {
                targets->update( context );
                preview->submit( context, size );
            } );
            if( views.empty() )
            {
                return std::nullopt;
            }
            REQUIRE( views.size() == 1 );
            return views[ 0 ];
        }

        const guid floor_id{ 4, 1 };
        std::unique_ptr<editor::view_target_pool> targets;
        std::unique_ptr<editor::mesh_preview_view> preview;
        offscreen_frames frames;
    };
}

TEST_CASE_FIXTURE( preview_fixture, "mesh_preview_view: メッシュのパイプラインで描き、シーンでは描き直さない。描くのは入力・カメラ・読めたメッシュが変わったときだけ" )
{
    preview->set_mesh( floor_id );
    auto first = submit();
    REQUIRE( first );
    CHECK( first->changed );
    CHECK_FALSE( first->uses_scene );
    CHECK( first->pipeline == editor::view_pipelines::mesh_preview );
    const render::mesh_preview* p = first->parameters.find<render::mesh_preview>();
    REQUIRE( p != nullptr );
    CHECK( p->mesh.id() == floor_id );
    CHECK( first->parameters.find<scene::debug_lines>() == nullptr );
    CHECK_FALSE( submit()->changed );

    preview->set_mode( render::mesh_preview_mode::normals );
    CHECK( submit()->changed );
    preview->set_mode( render::mesh_preview_mode::normals );
    CHECK_FALSE( submit()->changed );
    const float weights[] = { 0.25f };
    preview->set_morph_weights( weights );
    CHECK( submit()->changed );
    preview->set_morph_weights( weights );
    CHECK_FALSE( submit()->changed );
    scene::debug_draw lines;
    lines.line( glm::vec3( 0.0f ), glm::vec3( 1.0f ) );
    preview->set_lines( lines.take( 0.0f ) );
    auto with_lines = submit();
    CHECK( with_lines->changed );
    CHECK( with_lines->parameters.find<scene::debug_lines>() != nullptr );

    // 読めたら描き直す
    pump_until( [ & ] { return preview->mesh().ready(); }, [ & ] {
        meshes->update();
        std::this_thread::yield();
    } );
    CHECK( submit()->changed );
    CHECK_FALSE( submit()->changed );
    CHECK_FALSE( submit( glm::uvec2( 0 ) ) );   // 隠れている
}

TEST_CASE_FIXTURE( preview_fixture, "mesh_preview_view: 変わらないフレームは同じ入力をコピーせずに渡し、変えたら新しい値を渡す(古い値が残らない)" )
{
    preview->set_mesh( floor_id );
    scene::debug_draw lines;
    lines.line( glm::vec3( 0.0f ), glm::vec3( 1.0f ) );
    preview->set_lines( lines.take( 0.0f ) );
    const auto first = submit();
    REQUIRE( first );
    const auto second = submit();
    REQUIRE( second );
    // 同じもの(コピーしていない)
    CHECK( first->parameters.find<render::mesh_preview>() == second->parameters.find<render::mesh_preview>() );
    CHECK( first->parameters.find<scene::debug_lines>() == second->parameters.find<scene::debug_lines>() );

    const float weights[] = { 0.5f };
    preview->set_morph_weights( weights );
    preview->set_mode( render::mesh_preview_mode::uv_checker );
    lines.line( glm::vec3( 0.0f ), glm::vec3( 2.0f ) );
    lines.line( glm::vec3( 0.0f ), glm::vec3( 3.0f ) );
    preview->set_lines( lines.take( 0.0f ) );
    const auto changed = submit();
    REQUIRE( changed );
    const render::mesh_preview* p = changed->parameters.find<render::mesh_preview>();
    REQUIRE( p != nullptr );
    CHECK( p->mode == render::mesh_preview_mode::uv_checker );
    CHECK( p->morph_weights == std::vector<float>{ 0.5f } );
    const scene::debug_lines* shown = changed->parameters.find<scene::debug_lines>();
    REQUIRE( shown != nullptr );
    CHECK( shown->depth_tested.size() == 4 );   // 線 2 本の頂点

    const glm::vec3 before = p->light_direction;
    preview->orbit( glm::vec2( 200.0f, 0.0f ) );   // カメラを動かすと光も新しい向き
    const auto orbited = submit();
    REQUIRE( orbited );
    CHECK( glm::length( orbited->parameters.find<render::mesh_preview>()->light_direction - before ) > 0.1f );

    preview->set_lines( {} );   // 線を消す
    CHECK( submit()->parameters.find<scene::debug_lines>() == nullptr );
}

TEST_CASE_FIXTURE( preview_fixture, "mesh_preview_view: 全体を映すと境界球が収まる距離に。動かすと注目点が動き、寄るのは大きさに合わせて止まる" )
{
    asset::mesh_format::bounds b = {};
    b.center[ 1 ] = 2.0f;
    b.radius = 0.5f;
    preview->frame( b );
    CHECK( preview->target().y == doctest::Approx( 2.0f ) );
    const float framed = preview->distance();
    CHECK( framed > 0.5f );
    CHECK( framed < 3.0f );
    preview->pan( glm::vec2( 100.0f, 0.0f ), 200.0f );
    CHECK( glm::length( preview->target() - glm::vec3( 0.0f, 2.0f, 0.0f ) ) > 0.01f );
    for( int i = 0; i < 200; ++i )
    {
        preview->zoom( 1.0f );
    }
    CHECK( preview->distance() == doctest::Approx( 0.5f * 0.05f ) );
}

// --- mesh_document ---

TEST_CASE_FIXTURE( mesh_fixture, "mesh_document: 変換済みのメッシュとスケルトンを読み、右に中身を出す。スキンがあればライトマップのフィールドは止める" )
{
    editor::mesh_document& d = open();
    REQUIRE( d.inspection() );
    CHECK( d.load_problem().empty() );
    CHECK( d.meta_problem().empty() );
    CHECK_FALSE( d.loading() );
    CHECK( d.title() == "model.gltf" );
    CHECK( d.status() == texts.format( "mesh.status", 3, 1, 1 ) );
    CHECK( d.info().submesh_rows().size() == 1 );
    CHECK( d.info().lod_rows().size() == 1 );
    CHECK( d.info().bone_rows().size() == 3 );
    REQUIRE( d.morph_weights().size() == 2 );
    CHECK( d.morph_weights()[ 1 ] == doctest::Approx( 0.5f ) );   // 既定の重みで始める
    REQUIRE( d.probe() );
    CHECK_FALSE( d.probe()->second_uv );
    CHECK_FALSE( d.limits().lightmap_allowed );
    CHECK_FALSE( d.settings_panel().lightmap_uv_menu().enabled() );

    // ボーンを選び、もう一度で外す。ブレンドシェイプを全部 0 に
    d.select_bone( 2 );
    CHECK( d.selected_bone() == 2 );
    CHECK( doc.has_class( d.info().bone_rows()[ 2 ], "mesh-selected" ) );
    d.select_bone( 9 );
    CHECK( d.selected_bone() == -1 );
    d.set_morph_weight( 0, 0.75f );
    CHECK( d.morph_weights()[ 0 ] == doctest::Approx( 0.75f ) );
    d.reset_morphs();
    CHECK( d.morph_weights()[ 0 ] == 0.0f );
    CHECK( d.morph_weights()[ 1 ] == 0.0f );
    CHECK_FALSE( d.modified() );   // 見せ方は保存しない

    // 見出しを押すと畳む
    using section = editor::mesh_info_panel::section;
    const ui::node heading = d.info().heading( section::overview );
    REQUIRE( heading.valid() );
    frame( click_at( center( heading ) ) );
    CHECK( d.info().collapsed( section::overview ) );
    frame();
    frame( click_at( center( heading ) ) );
    CHECK_FALSE( d.info().collapsed( section::overview ) );
    d.info().toggle( section::skin );
    const asset::asset_entry ours = *database.find( model_id );
    d.assets_cooked( std::span( &ours, 1 ) );   // 読み直しても畳んだまま
    CHECK( d.info().collapsed( section::skin ) );
    CHECK( d.selected_bone() == -1 );

    // UV の帯へ
    frame();
    frame( click_at( center( d.toolbar().uv_button() ) ) );
    CHECK( d.mode() == editor::mesh_document::view_mode::uv );
    CHECK( d.uv_view().edge_count() == 3 );
    frame();
    frame( click_at( center( d.toolbar().model_button() ) ) );
    CHECK( d.mode() == editor::mesh_document::view_mode::model );
}

TEST_CASE_FIXTURE( lods_fixture, "mesh_document: 変換の設定は直すと ● が付き、元に戻せ、保存でメタファイルに書く(ほかのキーは残す)。変換し終えたら読み直す" )
{
    editor::mesh_document& d = open();
    REQUIRE( d.inspection() );
    CHECK( d.info().lod_rows().size() == 3 );
    CHECK( d.limits().lightmap_allowed );
    CHECK( d.settings_panel().lightmap_items().size() == 2 );   // 元ファイルに 2 つ目の UV が無い
    CHECK( d.settings() == cook::mesh_settings{} );

    d.set_lod( 2 );
    CHECK( d.lod() == 2 );
    CHECK( d.toolbar().lod_menu().selected() == 2u );
    CHECK( d.toolbar().lod_menu().items().size() == 3 );
    d.set_lod( 7 );
    CHECK( d.lod() == 2 );
    d.select_submesh( 1 );
    CHECK( d.selected_submesh() == 1 );
    d.select_submesh( 5 );
    CHECK( d.selected_submesh() == -1 );

    cook::mesh_settings next = d.settings();
    next.lod_count = 2;
    next.lightmap_uv = cook::lightmap_uv_mode::automatic;
    next.lightmap_resolution = 128;
    d.set_settings( next, "test" );
    frame();   // 元に戻すの 1 操作にまとめる
    CHECK( d.modified() );
    CHECK( d.settings_panel().lod_count_field().value() == doctest::Approx( 2.0 ) );
    CHECK( d.settings_panel().lightmap_uv_menu().selected() == 1u );
    REQUIRE( d.history().can_undo() );
    d.history().undo();
    CHECK_FALSE( d.modified() );
    d.history().redo();
    CHECK( d.settings().lightmap_resolution == 128u );

    REQUIRE( d.save() );
    CHECK_FALSE( d.modified() );
    REQUIRE( saved );
    CHECK( *saved == file );
    const std::string meta = read_text( asset::meta_path_for( file ) );
    CHECK( meta.find( "scale = 2" ) != std::string::npos );
    CHECK( meta.find( "lod_count = 2" ) != std::string::npos );
    CHECK( meta.find( "lightmap_uv = auto" ) != std::string::npos );
    CHECK( meta.find( "lightmap_resolution = 128" ) != std::string::npos );

    // 変換し終えた(同じ GUID)ら読み直す。ほかのものでは読まない
    const asset::asset_entry other{ .id = id( 77 ), .type = "mesh" };
    d.assets_cooked( std::span( &other, 1 ) );
    CHECK( d.lod() == 2 );
    const asset::asset_entry ours = *database.find( model_id );
    d.assets_cooked( std::span( &ours, 1 ) );
    REQUIRE( d.inspection() );
    CHECK( d.lod() == 2 );   // LOD はそのまま(数に収める)
}

TEST_CASE_FIXTURE( floor_fixture, "mesh_document: UV の組が 2 つあれば選べ、ライトマップの UV を見せる" )
{
    editor::mesh_document& d = open();
    REQUIRE( d.inspection() );
    CHECK( d.inspection()->uv_set_count() == 2 );
    d.set_view_mode( editor::mesh_document::view_mode::uv );
    d.set_uv_set( 1 );
    CHECK( d.uv_set() == 1u );
    CHECK( d.uv_view().edge_count() == 5 );
    d.set_uv_set( 4 );
    CHECK( d.uv_set() == 0u );
    d.set_uv_background( editor::uv_background::base_color );
    CHECK( d.background() == editor::uv_background::base_color );
    d.set_display( render::mesh_preview_mode::uv_checker );
    CHECK( d.toolbar().display_menu().selected() == static_cast<u32>( render::mesh_preview_mode::uv_checker ) );
    d.set_overlays( { .wireframe = true, .bounds = true, .bones = false } );
    CHECK( d.overlays().wireframe );
    CHECK_FALSE( d.wireframe_truncated() );
}

TEST_CASE_FIXTURE( slots_fixture, "mesh_document: UV のベースカラーの背景は、選んだサブメッシュのスロットの既定のマテリアル(変換済みのメッシュの。無ければエンジンの既定)" )
{
    editor::mesh_document& d = open( &materials );
    REQUIRE( d.inspection() );
    REQUIRE( d.inspection()->material_slots().size() == 3 );
    d.set_view_mode( editor::mesh_document::view_mode::uv );
    d.set_uv_background( editor::uv_background::base_color );
    d.select_submesh( 1 );   // masked: 赤
    pump_until( [ & ] { return d.uv_view().flat_color().g == 0; }, [ & ] {
        materials.update();
        textures.update();
        frame();
        std::this_thread::yield();
    } );
    CHECK( d.uv_view().flat_color() == ui::color{ 255, 0, 0, 255 } );
    d.select_submesh( 0 );   // opaque: 割り当てが無い → 既定の明るい灰色
    frame();
    const ui::color grey = d.uv_view().flat_color();
    CHECK( grey.r == grey.g );
    CHECK( grey.r > 200 );
}

TEST_CASE_FIXTURE( uncooked_fixture, "mesh_document: 変換していなければそう出し、設定だけ直せる。元ファイルの UV が無いのに source なら注意" )
{
    editor::mesh_document& d = open();
    CHECK_FALSE( d.inspection() );
    CHECK( d.load_problem() == texts( "mesh.not_cooked" ) );
    CHECK( d.settings().lightmap_uv == cook::lightmap_uv_mode::source );
    CHECK( d.settings_panel().lightmap_items().size() == 3 );   // 今の値は選べるまま
    CHECK( d.limits().lightmap_allowed );
    CHECK( d.limits().source_uv == false );
    cook::mesh_settings next = d.settings();
    next.optimize = false;
    d.set_settings( next, "test" );
    CHECK( d.can_save() );
}

TEST_CASE( "mesh_settings_state: 元に戻すの状態との行き来" )
{
    const cook::mesh_settings s{ .optimize = false,
                                 .lod_count = 3,
                                 .lod_reduction = 0.3f,
                                 .lightmap_uv = cook::lightmap_uv_mode::source,
                                 .lightmap_resolution = 1024 };
    CHECK( editor::mesh_settings_from_state( editor::mesh_settings_state( s ) ) == s );
    CHECK( editor::mesh_settings_from_state( "broken" ) == cook::mesh_settings{} );
}

TEST_CASE( "ワークスペース: モデルは 6 番目(オーディオの後)で、メッシュのアイコン" )
{
    const auto table = editor::workspace_table();
    REQUIRE( table.size() >= 6 );
    CHECK( table[ 5 ].id == editor::workspaces::model );
    CHECK( table[ 5 ].icon == "mesh" );
    CHECK( editor::find_workspace( "model" ) == &table[ 5 ] );
}

TEST_CASE( "unique_edges: 三角形の辺を集め、共有する辺を 1 本に(番号の小さい方が a)" )
{
    const std::vector<u32> quad = { 0, 1, 2, 0, 2, 3 };
    const std::vector<editor::mesh_edge> edges = editor::unique_edges( quad );
    REQUIRE( edges.size() == 5 );
    CHECK( edges[ 0 ].a == 0 );
    CHECK( edges[ 0 ].b == 1 );
    for( const editor::mesh_edge& e : edges )
    {
        CHECK( e.a < e.b );
    }
    const std::vector<u32> other = { 2, 3, 4 };
    const std::vector<std::span<const u32>> parts = { quad, other };
    CHECK( editor::unique_edges( parts ).size() == 5 + 2 );   // 2-3 は共有
}

TEST_CASE_FIXTURE( mesh_fixture, "mesh_document: メタファイルの値が読めなくても、メッシュを読めば理由は消えない(保存はできない)" )
{
    std::ofstream( asset::meta_path_for( file ), std::ios::binary | std::ios::trunc )
        << "# ne asset meta\nguid = " << model_id.to_string() << "\ntype = model\nlightmap_uv = sauce\n";
    editor::mesh_document& d = open();
    REQUIRE( d.inspection() );   // GUID は読める
    CHECK_FALSE( d.meta_problem().empty() );
    CHECK( d.load_problem().empty() );
    cook::mesh_settings next = d.settings();
    next.optimize = false;
    d.set_settings( next, "test" );
    CHECK( d.modified() );
    CHECK_FALSE( d.can_save() );
}

TEST_CASE_FIXTURE( mesh_fixture, "mesh_document: 読み込み中に変換し終えたら、読み終えてからもう一度読む。元ファイルは変わらなければ調べ直さない" )
{
    std::unique_ptr<job::scheduler> jobs = job::scheduler::create( { .worker_threads = 1 } ).value();
    document = std::make_unique<editor::mesh_document>( editor::mesh_document_desc{ .host = host, .panel = "doc.1", .file = file, .assets = &database, .jobs = jobs.get() } );
    REQUIRE( document->loading() );
    const asset::asset_entry ours = *database.find( model_id );
    document->assets_cooked( std::span( &ours, 1 ) );   // 読み込み中
    for( int i = 0; i < 2000 && ( document->loading() || !document->inspection() ); ++i )
    {
        frame();
        std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
    }
    REQUIRE( document->inspection() );
    REQUIRE( document->probe() );
    CHECK_FALSE( document->loading() );
    document.reset();
}

TEST_CASE_FIXTURE( lods_fixture, "mesh_document: 右の列はタブの高さに収まり、はみ出す中身はスクロールする" )
{
    doc.edit_layout( view ).height = ui::length::px( 240.0f );
    editor::mesh_document& d = open();
    frame();
    const ui::rect side = doc.bounds( d.side() );
    CHECK( side.max.y <= 240.0f + 0.5f );
    CHECK( doc.bounds( d.info().lod_rows().back() ).max.y > side.max.y );   // 下のほうは隠れている(スクロールで見る)
}

TEST_CASE_FIXTURE( mesh_fixture, "mesh_info_panel: ボーンのマークを押すと子孫を畳み(ボーンは選ばない)、もう一度で開く。読み直しても畳んだまま" )
{
    editor::mesh_document& d = open();
    editor::mesh_info_panel& info = d.info();
    REQUIRE( info.bone_rows().size() == 3 );   // root → spine → head
    CHECK( info.bone_fold_button( 0 ).valid() );
    CHECK( info.bone_fold_button( 1 ).valid() );
    CHECK_FALSE( info.bone_fold_button( 2 ).valid() );   // 子が無い
    CHECK_FALSE( info.bone_hidden( 2 ) );

    const ui::node fold = info.bone_fold_button( 0 );
    REQUIRE( doc.bounds( fold ).max.y < 700.0f );
    frame( click_at( center( fold ) ) );
    CHECK( info.bone_folded( 0 ) );
    CHECK( info.bone_hidden( 1 ) );
    CHECK( info.bone_hidden( 2 ) );
    CHECK( doc.has_class( info.bone_rows()[ 2 ], "mesh-hidden" ) );
    CHECK( d.selected_bone() == -1 );   // マークは選ばない

    info.toggle_bone( 1 );   // 隠れたボーンも畳める(開いても先祖が畳まれていれば隠れたまま)
    info.toggle_bone( 0 );
    CHECK_FALSE( info.bone_hidden( 1 ) );
    CHECK( info.bone_hidden( 2 ) );

    const asset::asset_entry ours = *database.find( model_id );
    d.assets_cooked( std::span( &ours, 1 ) );
    CHECK( d.info().bone_folded( 1 ) );
    CHECK( d.info().bone_hidden( 2 ) );
    d.info().toggle_bone( 1 );
    CHECK_FALSE( d.info().bone_hidden( 2 ) );
    d.info().toggle_bone( 2 );   // 子が無ければ何もしない
    CHECK_FALSE( d.info().bone_folded( 2 ) );
}

TEST_CASE_FIXTURE( lods_fixture, "mesh_document: 「保存して適用」は直したときだけ押せ、保存して変換を待つ。変換し終えたら読み直し、できなければ理由を出す" )
{
    editor::mesh_document& d = open();
    editor::mesh_settings_panel& panel = d.settings_panel();
    CHECK_FALSE( panel.apply_enabled() );
    CHECK( ( doc.state( panel.apply_button() ) & ui::state_bit::disabled ) != 0 );

    cook::mesh_settings next = d.settings();
    next.lod_count = 2;
    d.set_settings( next, "test" );
    frame();
    CHECK( panel.apply_enabled() );
    d.info().toggle( editor::mesh_info_panel::section::overview );   // ボタンを画面に入れる
    d.info().toggle( editor::mesh_info_panel::section::lods );
    frame();
    REQUIRE( doc.bounds( panel.apply_button() ).max.y < 700.0f );
    frame( click_at( center( panel.apply_button() ) ) );
    REQUIRE( saved );
    CHECK_FALSE( d.modified() );
    CHECK( read_text( asset::meta_path_for( file ) ).find( "lod_count = 2" ) != std::string::npos );
    CHECK( d.cooking() );
    CHECK_FALSE( panel.apply_enabled() );   // 変換を待つ間は押せない

    // ほかのファイルの失敗では変わらない。自分のものなら理由を出して待つのをやめる
    const editor::cook_failure other{ .source = "other.gltf", .id = id( 5 ), .message = "x" };
    d.assets_cook_failed( std::span( &other, 1 ) );
    CHECK( d.cooking() );
    const editor::cook_failure own{ .source = "model.gltf", .id = model_id, .message = "壊れています" };   // GUID で見分ける
    d.assets_cook_failed( std::span( &own, 1 ) );
    CHECK_FALSE( d.cooking() );
    frame();
    CHECK( d.apply_problem() == texts.format( "mesh.cook_failed", "壊れています" ) );
    CHECK( d.settings_panel().apply_enabled() == d.can_save() );

    // もう一度直して保存し、変換し終えたら読み直す
    next.lod_count = 3;
    d.set_settings( next, "test" );
    REQUIRE( d.save() );
    CHECK( d.cooking() );
    CHECK( d.apply_problem().empty() );
    const asset::asset_entry ours = *database.find( model_id );
    d.assets_cooked( std::span( &ours, 1 ) );
    CHECK_FALSE( d.cooking() );
    REQUIRE( d.inspection() );
}

TEST_CASE_FIXTURE( lods_fixture, "mesh_document: 変換を頼めなければ待たずに、そう出す" )
{
    document = std::make_unique<editor::mesh_document>( editor::mesh_document_desc{
        .host = host, .panel = "doc.1", .file = file, .assets = &database, .saved = []( const std::filesystem::path& ) { return false; } } );
    editor::mesh_document& d = *document;
    cook::mesh_settings next = d.settings();
    next.optimize = false;
    d.set_settings( next, "test" );
    REQUIRE( d.save() );
    CHECK_FALSE( d.cooking() );
    CHECK( d.apply_problem() == texts( "mesh.not_cooking" ) );
    frame();
    CHECK_FALSE( d.settings_panel().apply_enabled() );   // 保存した(直したものは無い)
}

TEST_CASE_FIXTURE( lods_fixture, "mesh_document: モデルの GUID のメッシュを読む。変換し直したら読み直す" )
{
    editor::mesh_document& d = open();
    REQUIRE( d.inspection() );
    CHECK( d.info().lod_rows().size() == 3 );
    const asset::asset_entry model = *database.find( model_id );
    d.assets_cooked( std::span( &model, 1 ) );
    REQUIRE( d.inspection() );
    CHECK( d.info().lod_rows().size() == 3 );
}

TEST_CASE_FIXTURE( uncooked_fixture, "mesh_document: モデルを変換していなければ中身は無い" )
{
    editor::mesh_document& d = open();
    CHECK_FALSE( d.inspection() );
}
