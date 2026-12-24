// マテリアルのファイル(asset::parse_material / serialize_material)、render::material_assets(読み込み・読み直し)、
// gpu_scene のマテリアルの差し替え(mesh_renderer::materials)

#include "support/fake_platform.h"
#include "support/fake_rhi.h"
#include "support/gpu_assets_fixture.h"
#include "support/test_assets.h"

#include "ne/asset/asset_database.h"
#include "ne/asset/material_file.h"
#include "ne/job/job.h"
#include "ne/render/gpu_scene.h"
#include "ne/render/material_assets.h"
#include "ne/render/mesh_assets.h"
#include "ne/scene/scene.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstring>
#include <format>
#include <string>
#include <thread>

using namespace ne;
using namespace ne::render;
namespace mf = ne::asset::material_format;

namespace
{
    guid id( u64 n ) { return guid{ 0, n }; }

    std::span<const std::byte> bytes_of( const std::string& text ) { return std::as_bytes( std::span( text ) ); }

    // 1: マテリアルのスロット 3 つ(サブメッシュ s がスロット s)のメッシュ / 2: 1 と同じで、スロットの既定のマテリアルが 20・無し・20 / 10: テクスチャ / 20: テクスチャ 10 を使う、アルファで抜く両面のマテリアル / 21: 値だけ / 22: 壊れた
    std::string material_20() { return std::format( "base_color = 1 0 0 1\nbase_color_texture = {}\nalpha = mask\ndouble_sided = true\n", id( 10 ).to_string() ); }

    struct fixture : test::gpu_assets_fixture
    {
        fixture() : gpu_assets_fixture( 2 )
        {
            folder.add_material_mesh( id( 1 ) );
            const guid defaults[] = { id( 20 ), guid{}, id( 20 ) };
            folder.add_material_mesh( id( 2 ), defaults );
            folder.add_texture( id( 10 ) );
            folder.add( id( 20 ), "material", "20.nmat", bytes_of( material_20() ) );
            folder.add( id( 21 ), "material", "21.nmat", bytes_of( "roughness = 0.25\n" ) );
            folder.add( id( 22 ), "material", "22.nmat", bytes_of( "nonsense\n" ) );
            load();
        }
    };
}

TEST_CASE( "asset::material_file: 書いて読むと同じ。書いていないキーは既定、テクスチャは有効なものだけ書く。書き間違いは行の番号とキーを添えて失敗" )
{
    mf::material m = asset::default_material();
    CHECK( m.base_color[ 3 ] == 1.0f );
    CHECK( m.roughness == 0.5f );
    CHECK( m.alpha == mf::alpha_mode::opaque );
    m.base_color[ 0 ] = 0.25f;
    m.emissive[ 2 ] = 3.5f;
    m.metallic = 1.0f;
    m.alpha = mf::alpha_mode::blend;
    m.flags = mf::material_flag_double_sided;
    m.normal_texture = id( 7 );
    const std::string text = asset::serialize_material( m );
    CHECK( text.find( "normal_texture = " + id( 7 ).to_string() ) != std::string::npos );
    CHECK( text.find( "base_color_texture" ) == std::string::npos );
    const auto parsed = asset::parse_material( text );
    REQUIRE( parsed );
    CHECK( std::memcmp( &parsed.value(), &m, sizeof( m ) ) == 0 );
    CHECK( asset::serialize_material( parsed.value() ) == text );

    const auto partial = asset::parse_material( "# コメント\n\n  roughness = 0.75  \r\n" );
    REQUIRE( partial );
    CHECK( partial->roughness == 0.75f );
    CHECK( partial->metallic == 0.0f );

    const auto error_of = []( std::string_view source ) {
        const auto r = asset::parse_material( source );
        REQUIRE_FALSE( r );
        return r.error().message;
    };
    CHECK( error_of( "roughness = 0.5\nshiny = 1\n" ).starts_with( "2 行目の shiny" ) );
    CHECK( error_of( "base_color = 1 1 1\n" ).find( "base_color" ) != std::string::npos );
    CHECK( error_of( "base_color = 1 1 1 1 1\n" ).find( "base_color" ) != std::string::npos );
    CHECK( error_of( "metallic = lots\n" ).find( "metallic" ) != std::string::npos );
    CHECK( error_of( "alpha = glass\n" ).find( "alpha" ) != std::string::npos );
    CHECK( error_of( "double_sided = yes\n" ).find( "double_sided" ) != std::string::npos );
    CHECK( error_of( "orm_texture = abc\n" ).find( "orm_texture" ) != std::string::npos );
    CHECK( error_of( "no equals\n" ).starts_with( "1 行目" ) );
}

TEST_CASE( "asset::material_file: シェーディングモデルと、そのモデルのキー。書いていないモデルのキーは既定、ほかのモデルのキーは失敗" )
{
    mf::material m = asset::default_material();
    m.base_color[ 0 ] = 0.25f;
    asset::set_shading_model( m, mf::shading_model::sheen );
    CHECK( m.model_color[ 0 ] == doctest::Approx( 0.5f ) );   // √(base_color)
    CHECK( m.model_color[ 1 ] == doctest::Approx( 1.0f ) );
    CHECK( m.model_values[ 0 ] == doctest::Approx( 0.5f ) );
    m.model_texture = id( 9 );
    const std::string text = asset::serialize_material( m );
    CHECK( text.find( "shading_model = sheen\n" ) != std::string::npos );
    CHECK( text.find( "sheen_texture = " + id( 9 ).to_string() ) != std::string::npos );
    CHECK( text.find( "clearcoat" ) == std::string::npos );
    const auto parsed = asset::parse_material( text );
    REQUIRE( parsed );
    CHECK( std::memcmp( &parsed.value(), &m, sizeof( m ) ) == 0 );

    // モデルの行は base_color と shading_model の後に読む(順は問わない)。書いていないキーはそのモデルの既定
    const auto hair = asset::parse_material( "hair_bitangent = true\nshading_model = hair\nhair_backlit = 0.25\n" );
    REQUIRE( hair );
    CHECK( hair->model == mf::shading_model::hair );
    CHECK( ( hair->model_flags & mf::material_model_flag_hair_bitangent ) != 0 );
    CHECK( hair->model_values[ 0 ] == doctest::Approx( 0.5f ) );
    CHECK( hair->model_values[ 1 ] == doctest::Approx( 0.25f ) );
    const auto subsurface = asset::parse_material( "shading_model = subsurface\nbase_color = 1 0.5 0.25 1\n" );
    REQUIRE( subsurface );
    CHECK( subsurface->model_color[ 2 ] == doctest::Approx( 0.25f ) );   // 表面下の色の既定は base_color

    CHECK( asset::serialize_material( asset::default_material() ).find( "shading_model" ) == std::string::npos );   // default_lit は書かない
    const auto wrong_model = asset::parse_material( "shading_model = clearcoat\nsheen_color = 1 1 1\n" );
    REQUIRE_FALSE( wrong_model );
    CHECK( wrong_model.error().message.starts_with( "2 行目の sheen_color" ) );
    CHECK_FALSE( asset::parse_material( "sheen_roughness = 0.5\n" ) );   // default_lit
    CHECK_FALSE( asset::parse_material( "shading_model = velvet\n" ) );
    CHECK_FALSE( asset::parse_material( "shading_model = hair\nhair_bitangent = up\n" ) );
}

TEST_CASE( "gpu_material_of: シェーディングモデルの値とモデルのテクスチャを GPU の形にする" )
{
    mf::material m = asset::default_material();
    asset::set_shading_model( m, mf::shading_model::clearcoat );
    m.model_values[ 1 ] = 0.3f;
    m.model_texture = id( 4 );
    const std::vector<guid> textures = material_textures( m );
    CHECK( std::ranges::find( textures, id( 4 ) ) != textures.end() );
    const texture_binding bound[] = { { id( 4 ), 17 } };
    const shader::material gpu = gpu_material_of( m, bound );
    CHECK( gpu.shading_model == static_cast<u32>( mf::shading_model::clearcoat ) );
    CHECK( gpu.model_texture == 17u );
    CHECK( gpu.model_values.x == doctest::Approx( 1.0f ) );
    CHECK( gpu.model_values.y == doctest::Approx( 0.3f ) );
    CHECK( gpu_material_of( asset::default_material(), {} ).model_texture == shader::invalid_index );
}

TEST_CASE_FIXTURE( fixture, "material_assets: テクスチャを待ってから ready(バインドレス番号・描き分けのフラグ)。壊れたものは failed。読み直すと値と content_hash が変わる" )
{
    const material_asset red = materials->load( id( 20 ) );
    const material_asset plain = materials->load( id( 21 ) );
    const material_asset broken = materials->load( id( 22 ) );
    update_until_loaded();
    REQUIRE( red.ready() );
    const texture_asset texture = textures->load( id( 10 ) );
    REQUIRE( texture.ready() );
    CHECK( red.get()->id == id( 20 ) );
    CHECK( red.get()->gpu.base_color_texture == texture.get()->bindless );
    CHECK( red.get()->gpu.base_color == glm::vec4( 1.0f, 0.0f, 0.0f, 1.0f ) );
    CHECK( red.get()->gpu.normal_texture == rhi::invalid_bindless_index );
    CHECK( red.get()->group_flags == ( shader::draw_group_flag_alpha_mask | shader::draw_group_flag_double_sided ) );
    REQUIRE( plain.ready() );
    CHECK( plain.get()->gpu.roughness == 0.25f );
    CHECK( plain.get()->group_flags == 0u );
    CHECK( broken.state() == asset::asset_state::failed );

    // 読み直す: ファイルを書き換えた(エディタで保存して変換し直した)
    const u64 before = plain.get()->content_hash;
    folder.add( id( 21 ), "material", "21.nmat", bytes_of( "roughness = 0.9\n" ) );
    materials->reload( id( 21 ) );
    materials->reload( id( 99 ) );   // 読んでいないもの: 何もしない
    update_until_loaded();
    REQUIRE( plain.ready() );
    CHECK( plain.get()->gpu.roughness == 0.9f );
    CHECK( plain.get()->content_hash != before );

    // 読み直しで壊れたら前の値のまま
    folder.add( id( 21 ), "material", "21.nmat", bytes_of( "roughness = broken\n" ) );
    materials->reload( id( 21 ) );
    update_until_loaded();
    REQUIRE( plain.ready() );
    CHECK( plain.get()->gpu.roughness == 0.9f );
}

TEST_CASE_FIXTURE( fixture, "material_assets: replace() はファイルの代わりに渡した中身で読み直す。後から頼んだものが勝ち、読めない中身は前の値のまま。入れ替えると revision() が変わる" )
{
    const material_asset plain = materials->load( id( 21 ) );
    update_until_loaded();
    REQUIRE( plain.ready() );
    const u64 before = plain.get()->content_hash;
    const u64 loaded_revision = materials->revision();

    const auto replace = [ & ]( const std::string& text ) { materials->replace( id( 21 ), std::vector<std::byte>( bytes_of( text ).begin(), bytes_of( text ).end() ) ); };
    replace( "roughness = 0.1\n" );
    replace( "roughness = 0.2\n" );
    replace( "roughness = 0.3\nshading_model = sheen\n" );
    CHECK( plain.get()->gpu.roughness == 0.25f );   // 最終処理が終わるまで前の値
    update_until_loaded();
    CHECK( plain.get()->gpu.roughness == doctest::Approx( 0.3f ) );
    CHECK( plain.get()->gpu.shading_model == static_cast<u32>( mf::shading_model::sheen ) );
    CHECK( plain.get()->content_hash != before );
    const u64 replaced_revision = materials->revision();
    CHECK( replaced_revision != loaded_revision );   // 描画スレッドはこれで描き直す

    replace( "nonsense\n" );
    update_until_loaded();
    CHECK( plain.get()->gpu.roughness == doctest::Approx( 0.3f ) );   // 読めない中身: 前の値のまま
    CHECK( materials->revision() == replaced_revision );
    materials->replace( id( 99 ), {} );                              // 読んでいないもの: 何もしない
    CHECK( materials->loading_count() == 0 );

    materials->reload( id( 21 ) );   // ファイルの値に戻す
    update_until_loaded();
    CHECK( plain.get()->gpu.roughness == 0.25f );
}

TEST_CASE_FIXTURE( fixture, "gpu_scene: サブメッシュはスロットのマテリアルを共有の並びで指し、描き分けもそのマテリアルで決める。空のスロットは既定(0 番)。同じ組はまとめ、読み直すと表を書き直す" )
{
    scene::scene world;
    entt::registry& entities = world.registry();
    gpu_scene gpu( *device, {} );
    const auto spawn = [ & ]( std::vector<material_asset> replaced ) {
        const entt::entity e = entities.create();
        entities.emplace<scene::transform>( e );
        entities.emplace<scene::mesh_renderer>( e, scene::mesh_renderer{ .mesh = meshes->load( id( 1 ) ), .materials = std::move( replaced ) } );
        return e;
    };
    const material_asset red = materials->load( id( 20 ) );
    const material_asset plain = materials->load( id( 21 ) );
    spawn( { red } );
    spawn( {} );
    spawn( { red, {} } );          // 後ろの空は詰める: 1 つ目と同じ組
    spawn( { {}, plain } );        // 2 つ目のスロットだけ
    update_until_loaded();
    gpu.apply( world.extract_changes() );

    std::size_t records = 0;
    for( const gpu_scene::mesh_record& record : gpu.meshes() )
    {
        records += record.mesh ? 1 : 0;
    }
    CHECK( records == 3 );
    REQUIRE( gpu.materials().size() == 3 );   // 既定と 20・21
    const shader::material fallback = default_gpu_material();
    CHECK( std::memcmp( &gpu.materials()[ 0 ], &fallback, sizeof( shader::material ) ) == 0 );

    const u32 shared = device->bindless_index( gpu.material_buffer() );
    bool saw_red = false;
    bool saw_plain = false;
    for( const gpu_scene::mesh_record& record : gpu.meshes() )
    {
        if( !record.mesh )
        {
            continue;
        }
        REQUIRE( record.ready );
        for( u32 s = 0; s < 3; ++s )   // LOD 0 のサブメッシュ(スロット s)
        {
            const shader::draw_group& group = gpu.groups()[ record.first_group + s ];
            CHECK( group.materials == shared );
            const material_asset* replaced = s < record.materials.size() && record.materials[ s ] ? &record.materials[ s ] : nullptr;
            if( !replaced )
            {
                CHECK( group.material_index == 0u );
                CHECK( group.flags == 0u );
                continue;
            }
            REQUIRE( group.material_index < gpu.materials().size() );
            CHECK( std::memcmp( &gpu.materials()[ group.material_index ], &replaced->get()->gpu, sizeof( shader::material ) ) == 0 );
            const bool is_red = replaced->id() == id( 20 );
            saw_red = saw_red || is_red;
            saw_plain = saw_plain || !is_red;
            CHECK( ( group.flags & shader::draw_group_flag_alpha_mask ) == ( is_red ? shader::draw_group_flag_alpha_mask : 0u ) );
            CHECK( ( group.flags & shader::draw_group_flag_double_sided ) == ( is_red ? shader::draw_group_flag_double_sided : 0u ) );
        }
    }
    CHECK( saw_red );
    CHECK( saw_plain );

    // 読み直すと、次の apply() で共有の並びを書き直す
    folder.add( id( 21 ), "material", "21.nmat", bytes_of( "roughness = 0.6\n" ) );
    materials->reload( id( 21 ) );
    update_until_loaded();
    gpu.apply( world.extract_changes() );
    const bool updated = std::ranges::any_of( gpu.materials(), []( const shader::material& m ) { return m.roughness == 0.6f; } );
    CHECK( updated );
}

TEST_CASE_FIXTURE( fixture, "gpu_scene: スロットのマテリアルが読み込み中の組は描かない。壊れたマテリアルは既定のものを使う" )
{
    scene::scene world;
    entt::registry& entities = world.registry();
    gpu_scene gpu( *device, {} );
    const entt::entity e = entities.create();
    entities.emplace<scene::transform>( e );
    entities.emplace<scene::mesh_renderer>( e, scene::mesh_renderer{ .mesh = meshes->load( id( 1 ) ), .materials = { materials->load( id( 22 ) ) } } );
    const material_asset waiting = materials->load( id( 20 ) );
    // メッシュだけ読み終わり、マテリアル 20 はまだ(テクスチャを待っている)
    while( meshes->loading_count() > 0 )
    {
        meshes->update();
        std::this_thread::yield();
    }
    const entt::entity other = entities.create();
    entities.emplace<scene::transform>( other );
    entities.emplace<scene::mesh_renderer>( other, scene::mesh_renderer{ .mesh = meshes->load( id( 1 ) ), .materials = { waiting } } );
    if( waiting.state() == asset::asset_state::loading )
    {
        materials->update();   // テクスチャはまだ update() していないので、最終処理できない
        gpu.apply( world.extract_changes() );
        const std::optional<u32> slot = gpu.find_instance( other );
        REQUIRE( slot );
        CHECK_FALSE( gpu.meshes()[ gpu.instances()[ *slot ].mesh_index ].ready );
    }
    update_until_loaded();
    gpu.apply( world.extract_changes() );
    for( const entt::entity entity : { e, other } )
    {
        const std::optional<u32> slot = gpu.find_instance( entity );
        REQUIRE( slot );
        const gpu_scene::mesh_record& record = gpu.meshes()[ gpu.instances()[ *slot ].mesh_index ];
        CHECK( record.ready );
        const shader::draw_group& group = gpu.groups()[ record.first_group ];
        CHECK( group.materials == device->bindless_index( gpu.material_buffer() ) );
        CHECK( ( group.material_index == 0u ) == ( entity == e ) );   // 壊れた: 既定(0 番)
    }
}

TEST_CASE_FIXTURE( fixture, "gpu_scene: 空のフィールドはメッシュの既定のマテリアル(gpu_scene に渡した関数で読む)。フィールドで替えたスロットは替えたもの。読む関数が無ければ既定(0 番)" )
{
    scene::scene world;
    entt::registry& entities = world.registry();
    gpu_scene gpu( *device, [ & ]( const guid& material ) { return materials->load( material ); } );
    gpu_scene plain_scene( *device, {} );   // 読む関数が無い
    const material_asset plain = materials->load( id( 21 ) );
    const entt::entity e = entities.create();
    entities.emplace<scene::transform>( e );
    entities.emplace<scene::mesh_renderer>( e, scene::mesh_renderer{ .mesh = meshes->load( id( 2 ) ), .materials = { {}, {}, plain } } );
    update_until_loaded();
    const scene::scene_delta delta = world.extract_changes();
    gpu.apply( delta );
    update_until_loaded();   // 既定のマテリアル 20 はメッシュを読んでから頼む(テクスチャを待つ)
    gpu.apply( {} );
    plain_scene.apply( delta );

    const auto groups_of = []( const gpu_scene& g ) {
        const auto record = std::ranges::find_if( g.meshes(), []( const gpu_scene::mesh_record& r ) { return static_cast<bool>( r.mesh ); } );
        REQUIRE( record != g.meshes().end() );
        REQUIRE( record->ready );
        return std::span( g.groups() ).subspan( record->first_group, 3 );
    };
    const auto red = groups_of( gpu );
    REQUIRE( red[ 0 ].material_index != 0u );   // 既定のマテリアル 20(アルファで抜く両面)
    CHECK( gpu.materials()[ red[ 0 ].material_index ].base_color.x == doctest::Approx( 1.0f ) );
    CHECK( ( red[ 0 ].flags & shader::draw_group_flag_alpha_mask ) != 0u );
    CHECK( red[ 1 ].material_index == 0u );   // 既定のマテリアルの無いスロット
    REQUIRE( red[ 2 ].material_index != 0u );   // フィールドで替えた 21(既定の 20 ではない)
    CHECK( gpu.materials()[ red[ 2 ].material_index ].roughness == doctest::Approx( 0.25f ) );
    CHECK( ( red[ 2 ].flags & shader::draw_group_flag_alpha_mask ) == 0u );

    const auto fallback = groups_of( plain_scene );
    CHECK( fallback[ 0 ].material_index == 0u );
    CHECK( fallback[ 2 ].material_index != 0u );
}

TEST_CASE_FIXTURE( test::gpu_assets_fixture, "texture_assets::set_skipped_mips(): 大きい方の mip を省いて読み直し、マテリアルと描画の表が新しい番号を指す。小さいものと keep_full_resolution() は省かない" )
{
    folder.add_material_mesh( id( 1 ) );
    folder.add_texture( id( 10 ), 256 );
    folder.add_texture( id( 11 ), 64 );
    folder.add_texture( id( 12 ), 256 );
    folder.add_texture( id( 13 ), 256 );
    folder.add( id( 20 ), "material", "20.nmat", bytes_of( std::format( "base_color_texture = {}\n", id( 10 ).to_string() ) ) );
    load();
    const texture_asset large = textures->load( id( 10 ) );
    const texture_asset small = textures->load( id( 11 ) );
    const texture_asset image = textures->load( id( 12 ) );
    const material_asset material = materials->load( id( 20 ) );
    textures->keep_full_resolution( id( 12 ) );
    scene::scene world;
    gpu_scene gpu( *device, {} );
    const entt::entity e = world.registry().create();
    world.registry().emplace<scene::transform>( e );
    world.registry().emplace<scene::mesh_renderer>( e, scene::mesh_renderer{ .mesh = meshes->load( id( 1 ) ), .materials = { material } } );
    const auto drawn_texture = [ & ] {
        gpu.apply( world.extract_changes() );
        return gpu.materials().size() == 2 ? gpu.materials()[ 1 ].base_color_texture : 0u;
    };
    update_until_loaded();
    CHECK( drawn_texture() == large.get()->bindless );
    REQUIRE( material.ready() );
    CHECK( large.get()->width == 256u );
    CHECK( large.get()->mip_count == 7u );
    const u64 content = material.get()->content_hash;
    const u32 full_index = large.get()->bindless;

    textures->set_skipped_mips( 2 );
    CHECK( large.get()->width == 256u );   // 読み直しが終わるまで前のまま
    const u64 revision = materials->revision();
    update_until_loaded();
    CHECK( large.get()->width == 64u );
    CHECK( large.get()->height == 64u );
    CHECK( large.get()->mip_count == 5u );
    CHECK( small.get()->width == 32u );    // 32 より小さくはしない
    CHECK( image.get()->width == 256u );
    CHECK( large.get()->bindless != full_index );
    CHECK( material.get()->gpu.base_color_texture == large.get()->bindless );
    CHECK( material.get()->texture_changes == 1u );
    CHECK( material.get()->content_hash == content );   // 中身は同じ(焼いた光などは作り直さない)
    CHECK( materials->revision() != revision );
    CHECK( drawn_texture() == large.get()->bindless );

    const texture_asset later = textures->load( id( 13 ) );   // 後から読むものにも効く
    textures->keep_full_resolution( id( 11 ) );               // 省いて読んだ後に頼んでも元に戻る
    update_until_loaded();
    CHECK( later.get()->width == 64u );
    CHECK( small.get()->width == 64u );

    textures->set_skipped_mips( 0 );
    update_until_loaded();
    CHECK( large.get()->width == 256u );
    CHECK( material.get()->gpu.base_color_texture == large.get()->bindless );
}
