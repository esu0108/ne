// マテリアルのタブ(engine/src/editor/material_document.h)

#include "editor/asset_operations.h"
#include "editor/color_picker.h"
#include "editor/material_document.h"
#include "editor/view_target_pool.h"
#include "ne/asset/asset_database.h"
#include "ne/asset/material_file.h"
#include "ne/asset/mesh_file.h"
#include "ne/asset/meta_file.h"
#include "ne/asset/texture_format.h"
#include "ne/core/utf8.h"
#include "ne/editor/editor_texts.h"
#include "ne/editor/selection.h"
#include "ne/job/job.h"
#include "ne/render/material_assets.h"
#include "support/editor_host_fixture.h"
#include "support/fake_rhi.h"
#include "support/gpu_assets_fixture.h"
#include "support/read_file.h"
#include "support/ui_input.h"
#include "support/test_assets.h"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

using namespace ne;
using namespace ne::test;
namespace mf = ne::asset::material_format;

namespace
{
    using test::read_text;

    void write( const std::filesystem::path& path, std::string_view text )
    {
        std::filesystem::create_directories( path.parent_path() );
        std::ofstream out( path, std::ios::binary | std::ios::trunc );
        out << text;
    }

    guid id( u64 n ) { return guid{ 0, n }; }

    struct material_fixture : editor_host_fixture
    {
        material_fixture() : editor_host_fixture( { .viewport = glm::vec2( 600.0f, 700.0f ) } )
        {
            write( file, "base_color = 1 0 0 1\nroughness = 0.25\n" );
            folder.add_texture( id( 10 ) );
            folder.add_texture( id( 11 ) );
            folder.add_mesh( id( 1 ) );
            // red.nmat を変換したもの(GUID 30。隣のメタファイルが指す)
            const std::string_view red = "base_color = 1 0 0 1\nroughness = 0.25\n";
            folder.add( id( 30 ), "material", "30.nmat", std::as_bytes( std::span( red ) ) );
            folder.finish();
            database = asset::asset_database::load( folder.path() ).value();
            services = editor::read_only_services( database );
        }
        ~material_fixture() override { document.reset(); }
        editor::editor_document* current_tab() override { return document.get(); }

        editor::material_document& open()
        {
            document = std::make_unique<editor::material_document>( editor::material_document_desc{
                .host = host, .panel = "doc.1", .file = file, .assets = &services, .saved = [ this ]( const std::filesystem::path& f ) { saved = f; return true; } } );
            frame();
            frame();
            return *document;
        }

        temp_folder files{ "material_document" };
        std::filesystem::path file = files / "red.nmat";
        asset_folder folder;
        asset::asset_database database;
        editor::asset_services services;
        std::optional<std::filesystem::path> saved;
        std::unique_ptr<editor::material_document> document;
    };
}

TEST_CASE_FIXTURE( material_fixture, "material_document: 値の行とウィジェット。直すと文字を書き直し、元に戻せ、保存するとファイルに書いて saved を呼ぶ" )
{
    editor::material_document& d = open();
    REQUIRE( d.valid() );
    REQUIRE( d.field_count() == 10 );
    CHECK( d.field_name( 0 ) == "shading_model" );
    CHECK( d.field_name( 1 ) == "base_color" );
    CHECK( d.field_name( 9 ) == "double_sided" );
    CHECK( d.value().roughness == 0.25f );
    CHECK_FALSE( d.modified() );
    CHECK( doc.text( d.texture( editor::material_document::texture_slot::base_color ).name() ) == texts( "material.no_texture" ) );

    // 両面のチェックを押す
    frame( click_at( center( d.field( 9 ).box() ) ) );
    frame();
    CHECK( ( d.value().flags & mf::material_flag_double_sided ) != 0 );
    CHECK( d.modified() );
    CHECK( d.text().find( "double_sided = true" ) != std::string::npos );
    CHECK( d.history().undo_name() == texts( "material.undo_edit" ) );

    d.history().undo();
    CHECK( ( d.value().flags & mf::material_flag_double_sided ) == 0 );
    CHECK_FALSE( d.modified() );
    d.history().redo();

    REQUIRE( d.save() );
    CHECK_FALSE( d.modified() );
    REQUIRE( saved );
    CHECK( *saved == file );
    const auto written = asset::parse_material( read_text( file ) );
    REQUIRE( written );
    CHECK( ( written->flags & mf::material_flag_double_sided ) != 0 );
    CHECK( written->roughness == 0.25f );
}

TEST_CASE_FIXTURE( material_fixture, "material_document: テクスチャの行を押すと変換済みのテクスチャの一覧、× で外す。アセットのパネルから落としても入る" )
{
    editor::material_document& d = open();
    using slot = editor::material_document::texture_slot;
    editor::asset_slot& color = d.texture( slot::base_color );
    frame( click_at( center( color.box() ) ) );
    REQUIRE( color.menu().is_open() );
    const std::vector<const asset::asset_entry*> listed = services.list( "texture" );
    REQUIRE( listed.size() == 2 );
    frame();
    frame();
    const ui::node item = menu_row_labeled( color.menu(), 0, listed[ 1 ]->source );
    REQUIRE( item.valid() );
    const guid chosen = listed[ 1 ]->id;
    frame( click_at( menu_row_center( color.menu(), item ) ) );
    CHECK( d.value().base_color_texture == chosen );
    frame();
    CHECK( doc.text( color.name() ) == path_to_utf8( utf8_to_path( listed[ 1 ]->source ).filename() ) );
    CHECK( d.history().undo_name() == texts( "material.undo_texture" ) );

    frame( click_at( center( color.clear_box() ) ) );
    CHECK_FALSE( d.value().base_color_texture.valid() );
    CHECK( d.text().find( "base_color_texture" ) == std::string::npos );

    // 法線の行の上で、ドラッグしてきたテクスチャを離す(メッシュは入らない)
    const asset::asset_entry* texture = database.find( id( 10 ) );
    const asset::asset_entry* mesh = database.find( id( 1 ) );
    frame();
    platform::input_state release = at( center( d.texture( slot::normal ).box() ) );
    release.pointer_events.push_back( { .button = platform::mouse_button::left, .down = false, .position = center( d.texture( slot::normal ).box() ) } );
    dragging = mesh;
    frame( release );
    CHECK_FALSE( d.value().normal_texture.valid() );
    dragging = texture;
    frame( release );
    dragging = nullptr;
    CHECK( d.value().normal_texture == id( 10 ) );
}

TEST_CASE_FIXTURE( material_fixture, "material_document: テクスチャの用途が行に合わなければ注意を出す(色の行は base_color・emissive のどちらでもよい)" )
{
    editor::material_document& d = open();
    using slot = editor::material_document::texture_slot;
    d.set_texture( slot::base_color, id( 10 ) );   // base_color の用途のテクスチャ
    d.set_texture( slot::normal, id( 10 ) );
    frame();
    CHECK( doc.has_class( d.texture( slot::base_color ).warning(), "as-hidden" ) );
    CHECK_FALSE( doc.has_class( d.texture( slot::normal ).warning(), "as-hidden" ) );
    CHECK( doc.text( d.texture( slot::normal ).warning() ) == texts.format( "material.usage_mismatch", texts( "assets.usage_base_color" ) ) );
    d.set_texture( slot::normal, {} );
    CHECK( doc.has_class( d.texture( slot::normal ).warning(), "as-hidden" ) );

    // 用途を normal に変えて変換し直した: 変換し終えたと知らせるまでは覚えている用途のまま
    const asset::asset_entry& texture = *database.find( id( 10 ) );
    {
        std::fstream ntex( texture.path, std::ios::binary | std::ios::in | std::ios::out );
        asset::texture_format::file_header header{};
        REQUIRE( ntex.read( reinterpret_cast<char*>( &header ), sizeof( header ) ) );
        header.texture_usage = asset::texture_format::usage::normal;
        ntex.seekp( 0 );
        ntex.write( reinterpret_cast<const char*>( &header ), sizeof( header ) );
    }
    frame();
    CHECK( doc.has_class( d.texture( slot::base_color ).warning(), "as-hidden" ) );
    d.assets_cooked( std::span( &texture, 1 ) );
    CHECK_FALSE( doc.has_class( d.texture( slot::base_color ).warning(), "as-hidden" ) );
    CHECK( doc.text( d.texture( slot::base_color ).warning() ) == texts.format( "material.usage_mismatch", texts( "assets.usage_normal" ) ) );
}

TEST_CASE_FIXTURE( material_fixture, "material_document: 読めないファイルは理由を出して保存させない。外で直したら読み直す" )
{
    write( file, "roughness = shiny\n" );
    editor::material_document& d = open();
    CHECK_FALSE( d.valid() );
    CHECK_FALSE( d.can_save() );
    CHECK( d.status().find( "roughness" ) != std::string::npos );
    write( file, "roughness = 0.75\n" );
    std::filesystem::last_write_time( file, std::filesystem::last_write_time( file ) + std::chrono::seconds( 2 ) );
    for( int i = 0; i < 40; ++i )
    {
        frame();
    }
    CHECK( d.valid() );
    CHECK( d.value().roughness == 0.75f );
}

TEST_CASE_FIXTURE( material_fixture, "material_document: シェーディングモデルを替えると、そのモデルの値とテクスチャの行だけを出し、値はモデルの既定にする" )
{
    editor::material_document& d = open();
    using slot = editor::material_document::texture_slot;
    const auto row_index = [ & ]( std::string_view key ) {
        for( std::size_t i = 0; i < d.model_row_count(); ++i )
        {
            if( d.model_row_key( i ) == key )
            {
                return i;
            }
        }
        FAIL( key );
        return std::size_t( 0 );
    };
    const auto shown = [ & ]( std::string_view key ) { return !doc.has_class( d.model_row_line( row_index( key ) ), "mat-hidden" ); };
    const auto choose_model = [ & ]( std::string_view model ) {
        frame( click_at( center( d.field( 0 ).box() ) ) );
        ui::context_menu* menu = d.field( 0 ).menu();
        REQUIRE( menu != nullptr );
        REQUIRE( menu->is_open() );
        frame( click_at( menu_row_center( *menu, menu_row_labeled( *menu, 0, model ) ) ) );
        frame();
    };
    CHECK_FALSE( shown( "sheen_color" ) );
    CHECK_FALSE( shown( "hair_scatter" ) );
    CHECK( doc.has_class( d.texture_line( slot::model ), "mat-hidden" ) );

    choose_model( "sheen" );
    REQUIRE( d.value().model == mf::shading_model::sheen );
    CHECK( d.value().model_color[ 0 ] == doctest::Approx( 1.0f ) );   // √(base_color)。基本色は 1 0 0
    CHECK( d.value().model_color[ 1 ] == doctest::Approx( 0.0f ) );
    CHECK( shown( "sheen_color" ) );
    CHECK( shown( "sheen_roughness" ) );
    CHECK_FALSE( shown( "clearcoat" ) );
    CHECK_FALSE( doc.has_class( d.texture_line( slot::model ), "mat-hidden" ) );
    CHECK( doc.text( d.texture_title( slot::model ) ) == texts( "material.sheen_texture" ) );
    CHECK( d.text().find( "shading_model = sheen" ) != std::string::npos );

    choose_model( "hair" );
    CHECK( d.value().model == mf::shading_model::hair );
    CHECK( d.value().model_color[ 0 ] == 0.0f );   // 前のモデルの値は残さない
    CHECK( shown( "hair_bitangent" ) );
    CHECK_FALSE( shown( "sheen_color" ) );
    CHECK( doc.has_class( d.texture_line( slot::model ), "mat-hidden" ) );   // 髪にはモデルのテクスチャが無い

    // モデルの値の行を直す(チェックのフィールド)
    frame( click_at( center( d.model_field( row_index( "hair_bitangent" ) ).box() ) ) );
    frame();
    CHECK( ( d.value().model_flags & mf::material_model_flag_hair_bitangent ) != 0 );
    CHECK( d.text().find( "hair_bitangent = true" ) != std::string::npos );
    d.history().undo();

    d.history().undo();
    CHECK( d.value().model == mf::shading_model::sheen );
    CHECK( shown( "sheen_color" ) );
    d.history().undo();
    CHECK( d.value().model == mf::shading_model::default_lit );
    CHECK_FALSE( shown( "sheen_color" ) );
}

TEST_CASE_FIXTURE( material_fixture, "material_document: 直した値は保存しなくても描いているマテリアルに見せ(1 フレームに 1 回)、保存せずに閉じるとファイルの値に戻す" )
{
    write( asset::meta_path_for( file ), std::format( "guid = {}\ntype = material\n", id( 30 ).to_string() ) );
    const std::unique_ptr<job::scheduler> jobs = job::scheduler::create( { .worker_threads = 1 } ).value();
    const std::unique_ptr<rhi::device> device = test::create_fake_device();
    render::texture_assets textures( *device, database, *jobs );
    auto materials = std::make_unique<render::material_assets>( database, *jobs, textures );
    render::material_asset shown = materials->load( id( 30 ) );
    const auto settle = [ & ] {
        do
        {
            materials->update();
            textures.update();
        } while( materials->loading_count() > 0 || textures.loading_count() > 0 );
        materials->update();
    };
    settle();
    REQUIRE( shown.ready() );

    document = std::make_unique<editor::material_document>( editor::material_document_desc{
        .host = host, .panel = "doc.1", .file = file, .assets = &services, .materials = materials.get() } );
    frame();
    document->update( 0.016f );
    settle();
    CHECK( shown.get()->gpu.roughness == 0.25f );   // 開いただけでは何もしない

    mf::material rough = document->value();
    rough.roughness = 0.75f;
    document->set_value( rough, "edit" );
    rough.roughness = 0.5f;
    document->set_value( rough, "edit" );   // 同じフレームに 2 回: 見せるのは最後の値だけ
    document->update( 0.016f );
    settle();
    CHECK( shown.get()->gpu.roughness == doctest::Approx( 0.5f ) );
    CHECK( document->modified() );

    document.reset();   // 保存せずに閉じた
    settle();
    CHECK( shown.get()->gpu.roughness == 0.25f );
    shown.reset();   // 読み込みの仕組みより先に手放す
    materials.reset();
}

// --- 並び・色・スライダー ---

namespace
{
    bool inside( const ui::document& d, ui::node n, ui::node container ) { return d.within( n, container ); }

    std::size_t field_index( editor::material_document& d, std::string_view name )
    {
        for( std::size_t i = 0; i < d.field_count(); ++i )
        {
            if( d.field_name( i ) == name )
            {
                return i;
            }
        }
        FAIL( name );
        return 0;
    }
}

TEST_CASE_FIXTURE( material_fixture, "material_document: 値は段に分け、テクスチャはその値の隣。名前の列は同じ幅、ウィジェットは幅に上限。段は畳め、値の無いモデルではモデルの段を隠す" )
{
    editor::material_document& d = open();
    using sec = editor::material_document::section;
    using slot = editor::material_document::texture_slot;
    const auto in_section = [ & ]( ui::node n, sec s ) { return inside( doc, n, d.section_body( s ) ); };
    CHECK( in_section( d.field( field_index( d, "base_color" ) ).box(), sec::surface ) );
    CHECK( in_section( d.texture_line( slot::base_color ), sec::surface ) );
    CHECK( in_section( d.field( field_index( d, "roughness" ) ).box(), sec::surface ) );
    CHECK( in_section( d.texture_line( slot::orm ), sec::surface ) );
    CHECK( in_section( d.texture_line( slot::normal ), sec::normal ) );
    CHECK( in_section( d.field( field_index( d, "normal_scale" ) ).box(), sec::normal ) );
    CHECK( in_section( d.field( field_index( d, "emissive" ) ).box(), sec::emission ) );
    CHECK( in_section( d.texture_line( slot::emissive ), sec::emission ) );
    CHECK( in_section( d.field( field_index( d, "alpha_cutoff" ) ).box(), sec::alpha ) );
    CHECK( in_section( d.texture_line( slot::model ), sec::model ) );
    // 基本色のすぐ下にそのテクスチャ
    CHECK( doc.bounds( d.texture_line( slot::base_color ) ).min.y > doc.bounds( d.field( field_index( d, "base_color" ) ).box() ).max.y );
    CHECK( doc.bounds( d.texture_line( slot::base_color ) ).max.y < doc.bounds( d.field( field_index( d, "metallic" ) ).box() ).min.y );

    // 名前の列は同じ幅、ウィジェットは 420 まで(タブは 600)
    const ui::node first_label = doc.first_child( doc.parent( doc.parent( d.field( 0 ).box() ) ) );
    const ui::node texture_label = doc.first_child( d.texture_line( slot::normal ) );
    CHECK( doc.bounds( first_label ).width() == doctest::Approx( 128.0f ) );
    CHECK( doc.bounds( texture_label ).width() == doctest::Approx( 128.0f ) );
    CHECK( doc.bounds( doc.parent( d.field( field_index( d, "roughness" ) ).box() ) ).width() <= 420.5f );

    // 値の無いモデル(default_lit)ではモデルの段を隠す
    CHECK( doc.has_class( d.section_heading( sec::model ), "mat-hidden" ) );
    asset::material_format::material sheen = d.value();
    asset::set_shading_model( sheen, mf::shading_model::sheen );
    d.set_value( sheen, "model" );
    frame();
    CHECK_FALSE( doc.has_class( d.section_heading( sec::model ), "mat-hidden" ) );

    // 見出しを押すと畳む
    click( d.section_heading( sec::surface ) );
    CHECK( doc.has_class( d.section_body( sec::surface ), "mat-hidden" ) );
    click( d.section_heading( sec::surface ) );
    CHECK_FALSE( doc.has_class( d.section_body( sec::surface ), "mat-hidden" ) );
}

TEST_CASE_FIXTURE( material_fixture, "material_document: 色のフィールドは見本(16 進)。押すと色を選ぶポップアップ: 四角のドラッグは 1 つの変更、16 進を打つと変わる" )
{
    editor::material_document& d = open();
    editor::field_editor& color = d.field( field_index( d, "base_color" ) );
    CHECK( doc.text( doc.first_child( color.box() ) ) == "#FF0000FF" );
    CHECK( color.picker() == nullptr );   // 押すまで作らない

    click( color.box() );
    REQUIRE( color.picker() != nullptr );
    editor::color_picker& picker = *color.picker();
    REQUIRE( picker.is_open() );
    frame();
    CHECK( picker.hsv().y == doctest::Approx( 1.0f ) );   // 赤: 彩度 1・明度 1

    // 四角の左下(彩度 0・明度 0 の近く)へドラッグ: 途中も値が変わり、元に戻すのは 1 回
    const ui::rect plane = picker.doc().bounds( picker.plane() );
    frame( press_at( plane.min + glm::vec2( 1.0f ) ) );
    frame( held_at( glm::vec2( plane.max.x - 1.0f, plane.min.y + 1.0f ) ) );   // 右上: 彩度 1・明度 1
    frame( held_at( glm::vec2( plane.min.x + 1.0f, plane.max.y - 1.0f ) ) );   // 左下: 黒の近く
    frame( release_at( glm::vec2( plane.min.x + 1.0f, plane.max.y - 1.0f ) ) );
    frame();
    CHECK( d.value().base_color[ 0 ] < 0.01f );
    CHECK( d.value().base_color[ 3 ] == doctest::Approx( 1.0f ) );   // 不透明度は残す
    CHECK( picker.hsv().x == doctest::Approx( 0.0f ) );              // 黒にしても色相は覚えている
    d.history().undo();
    CHECK( d.value().base_color[ 0 ] == doctest::Approx( 1.0f ) );
    CHECK_FALSE( d.history().can_undo() );
    frame();

    // 16 進(sRGB)を打つ: 緑。6 桁なら不透明度は今のまま
    ui::text_field& hex = *picker.hex_field();
    frame( click_at( center( picker.doc(), hex.box() ) ) );
    hex.select_all();
    frame( with_text( at( glm::vec2( -10.0f ) ), "#00ff00" ) );
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::enter ) );
    frame();
    CHECK( d.value().base_color[ 0 ] == doctest::Approx( 0.0f ) );
    CHECK( d.value().base_color[ 1 ] == doctest::Approx( 1.0f ) );
    CHECK( d.value().base_color[ 3 ] == doctest::Approx( 1.0f ) );
    CHECK( doc.text( doc.first_child( color.box() ) ) == "#00FF00FF" );

    // 外で変わった(元に戻した)ら、開いているポップアップも替わる
    d.history().undo();
    frame();
    CHECK( picker.value().r == doctest::Approx( 1.0f ) );

    // Esc で閉じる
    frame( with_key( at( glm::vec2( -10.0f ) ), platform::key::escape ) );
    CHECK_FALSE( picker.is_open() );
}

TEST_CASE_FIXTURE( material_fixture, "material_document: 発光は色と強さ(値 = 色 × 強さ)。黒から色を選ぶと強さ 1" )
{
    editor::material_document& d = open();
    editor::field_editor& emissive = d.field( field_index( d, "emissive" ) );
    REQUIRE( emissive.number() != nullptr );
    CHECK( emissive.number()->value() == 0.0 );

    click( emissive.box() );
    REQUIRE( emissive.picker() != nullptr );
    editor::color_picker& picker = *emissive.picker();
    const ui::rect plane = picker.doc().bounds( picker.plane() );
    frame( click_at( glm::vec2( plane.max.x - 1.0f, plane.min.y + 1.0f ) ) );   // 彩度 1・明度 1(赤)
    frame();
    CHECK( d.value().emissive[ 0 ] == doctest::Approx( 1.0f ).epsilon( 0.02 ) );
    CHECK( emissive.number()->value() == doctest::Approx( 1.0f ).epsilon( 0.02 ) );

    // 強さを 4 に: 色はそのまま 4 倍
    asset::material_format::material brighter = d.value();
    for( float& c : brighter.emissive )
    {
        c *= 4.0f;
    }
    d.set_value( brighter, "bright" );
    frame();
    CHECK( emissive.number()->value() == doctest::Approx( 4.0f ).epsilon( 0.02 ) );
    CHECK( doc.text( doc.first_child( emissive.box() ) ).starts_with( "#FF" ) );   // 見本は強さを掛けない色
}

TEST_CASE_FIXTURE( material_fixture, "material_document: 0〜1 の値はスライダー。押した所の値、ドラッグで続けて変わり、元に戻すのは 1 回。数のフィールドでも直せる" )
{
    editor::material_document& d = open();
    editor::field_editor& metallic = d.field( field_index( d, "metallic" ) );
    REQUIRE( metallic.number() != nullptr );
    CHECK( doc.bounds( metallic.number()->box() ).width() == doctest::Approx( 64.0f ) );   // 隣の数のフィールドはつぶれない
    CHECK( doc.bounds( d.field( field_index( d, "emissive" ) ).number()->box() ).width() == doctest::Approx( 96.0f ) );
    const ui::rect track = doc.bounds( metallic.box() );
    const float y = ( track.min.y + track.max.y ) * 0.5f;
    const auto x_at = [ & ]( float t ) { return track.min.x + track.width() * t; };

    frame( press_at( glm::vec2( x_at( 0.75f ), y ) ) );
    CHECK( d.value().metallic == doctest::Approx( 0.75f ).epsilon( 0.01 ) );
    frame( held_at( glm::vec2( x_at( 0.25f ), y ) ) );
    CHECK( d.value().metallic == doctest::Approx( 0.25f ).epsilon( 0.01 ) );
    frame( held_at( glm::vec2( x_at( 2.0f ), y ) ) );   // 外へ出ても 1 まで
    CHECK( d.value().metallic == doctest::Approx( 1.0f ) );
    frame( release_at( glm::vec2( x_at( 2.0f ), y ) ) );
    frame();
    d.history().undo();
    CHECK( d.value().metallic == doctest::Approx( 0.0f ) );
    CHECK_FALSE( d.history().can_undo() );
    frame();

    // 法線の強さは 0〜2
    editor::field_editor& normal_scale = d.field( field_index( d, "normal_scale" ) );
    REQUIRE( normal_scale.number() != nullptr );
    const ui::rect normal_track = doc.bounds( normal_scale.box() );
    frame( click_at( glm::vec2( normal_track.max.x - 0.5f, ( normal_track.min.y + normal_track.max.y ) * 0.5f ) ) );
    CHECK( d.value().normal_scale == doctest::Approx( 2.0f ).epsilon( 0.01 ) );
}

TEST_CASE( "color_picker: 色の変換(HSV・sRGB・16 進)" )
{
    CHECK( editor::hsv_to_rgb( { 0.0f, 1.0f, 1.0f } ) == glm::vec3( 1.0f, 0.0f, 0.0f ) );
    CHECK( editor::hsv_to_rgb( { 1.0f / 3.0f, 1.0f, 1.0f } ).g == doctest::Approx( 1.0f ) );
    const glm::vec3 hsv = editor::rgb_to_hsv( { 0.0f, 0.0f, 0.5f } );
    CHECK( hsv.x == doctest::Approx( 2.0f / 3.0f ) );
    CHECK( hsv.z == doctest::Approx( 0.5f ) );
    CHECK( editor::rgb_to_hsv( glm::vec3( 0.3f ) ).y == 0.0f );
    CHECK( editor::color_hex( { 1.0f, 0.0f, 0.0f, 1.0f }, false ) == "#FF0000" );
    CHECK( editor::color_hex( { 0.5f, 0.5f, 0.5f, 0.5f }, true ) == "#BCBCBC80" );   // 線形 0.5 は sRGB で BC
    const auto parsed = editor::parse_color_hex( " bcbcbc80 " );
    REQUIRE( parsed );
    CHECK( parsed->r == doctest::Approx( 0.5f ).epsilon( 0.01 ) );
    CHECK( parsed->a == doctest::Approx( 128.0f / 255.0f ) );
    CHECK_FALSE( editor::parse_color_hex( "#12345" ) );
    CHECK_FALSE( editor::parse_color_hex( "#zzzzzz" ) );
}

namespace
{
    // 確認の球があるタブ(偽の device。幅は view_size で決める)
    struct preview_tab_fixture : editor_host_fixture
    {
        preview_tab_fixture() : editor_host_fixture( { .viewport = glm::vec2( 1000.0f, 600.0f ), .view_size = glm::vec2( 900.0f, 500.0f ) } )
        {
            write( file, "base_color = 0 0 1 1\n" );
            gpu.load();
            targets = std::make_unique<editor::view_target_pool>( *gpu.device, "preview" );
        }
        ~preview_tab_fixture() override
        {
            document.reset();
            targets.reset();
        }
        editor::editor_document* current_tab() override { return document.get(); }

        gpu_assets_fixture gpu;
        temp_folder files{ "material_preview_tab" };
        std::filesystem::path file = files / "blue.nmat";
        std::unique_ptr<editor::view_target_pool> targets;
        std::unique_ptr<editor::material_document> document;
    };
}

TEST_CASE_FIXTURE( preview_tab_fixture, "material_document: 広いタブは左に球・右に値。狭いと縦に積む(球は上で高さを決めて、値はその下)" )
{
    document = std::make_unique<editor::material_document>(
        editor::material_document_desc{ .host = host, .panel = "doc.1", .file = file, .targets = targets.get(), .textures = gpu.textures.get() } );
    frame();
    frame();
    editor::material_document& d = *document;
    REQUIRE( d.split() != nullptr );
    CHECK( d.split()->row() );
    const ui::rect ball = doc.bounds( d.preview_box() );
    const ui::rect values = doc.bounds( d.values_column() );
    CHECK( ball.max.x <= values.min.x );
    CHECK( ball.width() == doctest::Approx( 340.0f ) );
    CHECK( ball.height() == doctest::Approx( 500.0f ) );   // 高さいっぱい

    // 狭くする: 縦に積む
    doc.edit_layout( view ).width = ui::length::px( 480.0f );
    frame();
    frame();
    CHECK_FALSE( d.split()->row() );
    const ui::rect top = doc.bounds( d.preview_box() );
    const ui::rect below = doc.bounds( d.values_column() );
    CHECK( top.height() == doctest::Approx( 240.0f ) );
    CHECK( top.width() == doctest::Approx( 480.0f ) );
    CHECK( below.min.y >= top.max.y );

    // 読めないファイル: 球も値も隠して理由
    write( file, "base_color = nope\n" );
    d.revert();
    frame();
    CHECK( doc.has_class( d.split()->box(), "mat-hidden" ) );
}
