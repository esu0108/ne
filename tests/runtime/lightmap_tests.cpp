// ライトマップのアトラス(render::pack_lightmaps)と、静的な物への割り当て(app::plan_lightmaps)、
// .nlmap の読み込み(render::lightmap_assets)、常駐描画シーンのインスタンスごとの割り当て(gpu_scene::instance_lightmaps)

#include "support/fake_rhi.h"
#include "support/test_assets.h"

#include "ne/app/lightmap_module.h"
#include "ne/asset/asset_database.h"
#include "ne/job/job.h"
#include "ne/render/gpu_mesh.h"
#include "ne/render/gpu_scene.h"
#include "ne/render/lightmaps.h"
#include "ne/render/mesh_assets.h"
#include "ne/scene/components.h"
#include "ne/scene/scene.h"

#include <doctest/doctest.h>

#include <random>
#include <thread>
#include <vector>

using namespace ne;

namespace
{
    // 同じページの 2 つの領域が重なる
    bool overlaps( const render::lightmap_placement& a, const render::lightmap_placement& b )
    {
        return a.page == b.page && a.x < b.x + b.size && b.x < a.x + a.size && a.y < b.y + b.size && b.y < a.y + a.size;
    }
}

TEST_SUITE( "lightmap" )
{
    TEST_CASE( "領域の 1 辺は √表面積 × テクセル密度 × scale を 4 の倍数に切り上げ、min_size から page_size の間" )
    {
        const render::lightmap_atlas_settings settings{ .texels_per_meter = 10.0f, .page_size = 256, .min_size = 8 };
        CHECK( render::lightmap_size( { .surface_area = 4.0f }, settings ) == 20 );                 // 2 m × 10
        CHECK( render::lightmap_size( { .surface_area = 1.0f }, settings ) == 12 );                 // 10 → 12
        CHECK( render::lightmap_size( { .surface_area = 4.0f, .scale = 2.0f }, settings ) == 40 );
        CHECK( render::lightmap_size( { .surface_area = 0.01f }, settings ) == 8 );                 // 小さい物は min_size
        CHECK( render::lightmap_size( { .surface_area = 1.0e6f }, settings ) == 256 );              // ページより大きくしない
        CHECK( render::lightmap_size( { .surface_area = 4.0f, .scale = 0.0f }, settings ) == 8 );
    }

    TEST_CASE( "詰め込み: 領域はページの中で重ならず、4 の倍数の位置。scale_offset はページの UV。入らなければ次のページ" )
    {
        std::mt19937 random( 7 );
        std::uniform_real_distribution<float> area( 0.05f, 30.0f );
        std::vector<render::lightmap_request> requests;
        for( int i = 0; i < 300; ++i )
        {
            requests.push_back( { .surface_area = area( random ) } );
        }
        const render::lightmap_atlas_settings settings{ .texels_per_meter = 8.0f, .page_size = 256, .min_size = 8 };
        const render::lightmap_atlas atlas = render::pack_lightmaps( requests, settings );
        REQUIRE( atlas.placements.size() == requests.size() );
        CHECK( atlas.page_count >= 2 );

        u64 used = 0;
        int bad = 0, overlapped = 0;
        for( std::size_t i = 0; i < atlas.placements.size(); ++i )
        {
            const render::lightmap_placement& p = atlas.placements[ i ];
            bad += p.page >= atlas.page_count || p.x + p.size > 256 || p.y + p.size > 256 || p.x % 4 != 0 || p.y % 4 != 0 ||
                   p.size != render::lightmap_size( requests[ i ], settings );
            bad += p.scale_offset != glm::vec4( p.size / 256.0f, p.size / 256.0f, p.x / 256.0f, p.y / 256.0f );
            used += static_cast<u64>( p.size ) * p.size;
            for( std::size_t j = 0; j < i; ++j )
            {
                overlapped += overlaps( p, atlas.placements[ j ] );
            }
        }
        CHECK( bad == 0 );
        CHECK( overlapped == 0 );
        CHECK( static_cast<double>( used ) > 0.7 * ( atlas.page_count - 1 ) * 256.0 * 256.0 );   // 最後のページ以外はよく詰まっている

        // 1 つだけ・空
        CHECK( render::pack_lightmaps( std::span( requests.data(), 1 ), settings ).page_count == 1 );
        CHECK( render::pack_lightmaps( {}, settings ).page_count == 0 );
    }

    TEST_CASE( "plan_lightmaps: static_object・lightmap_scale > 0・ライトマップの UV のあるメッシュだけ。表面積はワールドの拡大で変わる" )
    {
        test::asset_folder folder;
        folder.add_floor_mesh( guid{ 0, 1 }, 1.0f, 0.0f, true );   // 2 m × 2 m、ライトマップの UV あり
        folder.add_floor_mesh( guid{ 0, 2 }, 1.0f );                // UV なし
        folder.finish();
        const asset::asset_database database = asset::asset_database::load( folder.path() ).value();
        const std::unique_ptr<job::scheduler> jobs = job::scheduler::create( { .worker_threads = 2 } ).value();
        const std::unique_ptr<rhi::device> device = test::create_fake_device();
        render::mesh_assets meshes{ *device, database, *jobs };
        const auto with_uv = meshes.load( guid{ 0, 1 } );
        const auto without_uv = meshes.load( guid{ 0, 2 } );

        scene::scene world;
        entt::registry& registry = world.registry();
        const auto add = [ & ]( const asset::asset<render::gpu_mesh>& mesh, bool is_static, float lightmap_scale, float scale ) {
            const entt::entity e = registry.create();
            registry.emplace<scene::transform>( e, scene::transform{ .scale = glm::vec3( scale ) } );
            registry.emplace<scene::mesh_renderer>( e, scene::mesh_renderer{ .mesh = mesh, .static_object = is_static, .lightmap_scale = lightmap_scale } );
            return e;
        };
        const entt::entity big = add( with_uv, true, 1.0f, 2.0f );   // 4 m × 4 m
        const entt::entity small = add( with_uv, true, 1.0f, 1.0f );
        add( with_uv, false, 1.0f, 1.0f );   // 動く物
        add( with_uv, true, 0.0f, 1.0f );    // ライトマップを使わない
        add( without_uv, true, 1.0f, 1.0f );
        world.update_world_transforms();

        const scene::lightmaps settings{ .texels_per_meter = 10.0f, .page_resolution = 256 };
        CHECK( app::plan_lightmaps( registry, settings ).loading == 3 );   // 静的な 3 つが読み込み中(UV があるかまだ分からない)
        while( meshes.loading_count() > 0 )
        {
            meshes.update();
            std::this_thread::yield();
        }
        meshes.update();

        const app::lightmap_layout layout = app::plan_lightmaps( registry, settings );
        CHECK( layout.loading == 0 );
        CHECK( layout.page_count == 1 );
        REQUIRE( layout.targets.size() == 2 );
        for( const app::lightmap_target& t : layout.targets )
        {
            CHECK( app::uses_lightmap( registry, t.entity ) );
            CHECK( t.placement.size == ( t.entity == big ? 40u : 20u ) );
            CHECK( ( t.entity == big || t.entity == small ) );
        }
    }
}

TEST_SUITE( "lightmap" )
{
    TEST_CASE( "lightmap_assets: 変換後の .nlmap をページごとに色(BC6H)と向き(BC7)のテクスチャにし、ページの表を作る。変換前は失敗" )
    {
        test::asset_folder folder;
        folder.add_lightmap( guid{ 0, 1 }, 3, 8 );
        folder.add( guid{ 0, 2 }, "lightmaps", "raw.nlmap", test::make_lightmap_file( guid{ 0, 2 }, 1, 8, false ) );
        folder.add_broken( guid{ 0, 3 }, "lightmaps" );
        folder.finish();
        const asset::asset_database database = asset::asset_database::load( folder.path() ).value();
        const std::unique_ptr<job::scheduler> jobs = job::scheduler::create( { .worker_threads = 2 } ).value();
        const std::unique_ptr<rhi::device> device = test::create_fake_device();
        render::lightmap_assets lightmap_store( *device, database, *jobs );
        const render::lightmap_asset cooked = lightmap_store.load( guid{ 0, 1 } );
        const render::lightmap_asset raw = lightmap_store.load( guid{ 0, 2 } );
        const render::lightmap_asset broken = lightmap_store.load( guid{ 0, 3 } );
        while( lightmap_store.loading_count() > 0 )
        {
            lightmap_store.update();
            std::this_thread::yield();
        }
        lightmap_store.update();
        REQUIRE( cooked.ready() );
        const render::gpu_lightmap& lightmap = *cooked.get();
        CHECK( lightmap.page_count == 3 );
        CHECK( lightmap.resolution == 8 );
        REQUIRE( lightmap.textures.size() == 6 );
        CHECK( device->texture_description( lightmap.textures[ 0 ] ).texture_format == rhi::format::bc6h_ufloat );
        CHECK( device->texture_description( lightmap.textures[ 1 ] ).texture_format == rhi::format::bc7_unorm );
        CHECK( device->texture_description( lightmap.textures[ 1 ] ).width == 8 );
        CHECK( lightmap.pages_bindless != rhi::invalid_bindless_index );
        CHECK( raw.failed() );
        CHECK( broken.failed() );
    }

    TEST_CASE( "scene_lightmap: シーンの最初の enabled で結果のある scene::lightmaps" )
    {
        entt::registry registry;
        CHECK_FALSE( app::scene_lightmap( registry ) );
        test::asset_folder folder;
        folder.add_lightmap( guid{ 0, 1 } );
        folder.finish();
        const asset::asset_database database = asset::asset_database::load( folder.path() ).value();
        const std::unique_ptr<job::scheduler> jobs = job::scheduler::create( { .worker_threads = 1 } ).value();
        const std::unique_ptr<rhi::device> device = test::create_fake_device();
        render::lightmap_assets lightmap_store( *device, database, *jobs );
        registry.emplace<scene::lightmaps>( registry.create() );   // 結果なし
        registry.emplace<scene::lightmaps>( registry.create(), scene::lightmaps{ .data = lightmap_store.load( guid{ 0, 1 } ), .enabled = false } );
        CHECK_FALSE( app::scene_lightmap( registry ) );
        const entt::entity used = registry.create();
        registry.emplace<scene::lightmaps>( used, scene::lightmaps{ .data = lightmap_store.load( guid{ 0, 1 } ) } );
        CHECK( app::scene_lightmap( registry ) == registry.get<scene::lightmaps>( used ).data );
        registry.clear();
    }

    TEST_CASE( "gpu_scene: lightmap_instance の割り当てとメッシュのライトマップの UV を instance_lightmaps に入れる。外す・消すと戻る" )
    {
        test::asset_folder folder;
        folder.add_floor_mesh( guid{ 0, 1 }, 1.0f, 0.0f, true );
        folder.add_floor_mesh( guid{ 0, 2 }, 1.0f );   // UV なし
        folder.finish();
        const asset::asset_database database = asset::asset_database::load( folder.path() ).value();
        const std::unique_ptr<job::scheduler> jobs = job::scheduler::create( { .worker_threads = 2 } ).value();
        const std::unique_ptr<rhi::device> device = test::create_fake_device();
        render::mesh_assets meshes{ *device, database, *jobs };
        const auto with_uv = meshes.load( guid{ 0, 1 } );
        const auto without_uv = meshes.load( guid{ 0, 2 } );
        while( meshes.loading_count() > 0 )
        {
            meshes.update();
            std::this_thread::yield();
        }
        meshes.update();

        scene::scene world;
        entt::registry& registry = world.registry();
        render::gpu_scene gpu( *device, {} );
        const auto add = [ & ]( const asset::asset<render::gpu_mesh>& mesh, std::optional<scene::lightmap_instance> lightmap ) {
            const entt::entity e = registry.create();
            registry.emplace<scene::transform>( e );
            registry.emplace<scene::mesh_renderer>( e, scene::mesh_renderer{ .mesh = mesh, .static_object = true } );
            if( lightmap )
            {
                registry.emplace<scene::lightmap_instance>( e, *lightmap );
            }
            return e;
        };
        const entt::entity first = add( with_uv, std::nullopt );
        const entt::entity baked = add( with_uv, scene::lightmap_instance{ .page = 1, .scale_offset = glm::vec4( 0.5f, 0.5f, 0.25f, 0.0f ) } );
        const entt::entity no_uv = add( without_uv, scene::lightmap_instance{ .page = 0 } );
        gpu.apply( world.extract_changes() );
        const auto lightmap_of = [ & ]( entt::entity e ) { return gpu.instance_lightmaps()[ *gpu.find_instance( e ) ]; };
        CHECK( lightmap_of( first ).page == shader::invalid_index );
        CHECK( lightmap_of( baked ).page == 1 );
        CHECK( lightmap_of( baked ).scale_offset == glm::vec4( 0.5f, 0.5f, 0.25f, 0.0f ) );
        CHECK( lightmap_of( baked ).uvs == device->bindless_index( with_uv.get()->lightmap_uvs ) );
        CHECK( lightmap_of( no_uv ).page == 0 );
        CHECK( lightmap_of( no_uv ).uvs == shader::invalid_index );   // メッシュに UV が無い

        registry.destroy( first );   // 末尾が空いた所へ移っても割り当ては一緒
        gpu.apply( world.extract_changes() );
        CHECK( lightmap_of( baked ).page == 1 );
        CHECK( lightmap_of( no_uv ).page == 0 );
        registry.remove<scene::lightmap_instance>( baked );
        registry.patch<scene::lightmap_instance>( no_uv, []( scene::lightmap_instance& l ) { l.page = 3; } );
        gpu.apply( world.extract_changes() );
        CHECK( lightmap_of( baked ).page == shader::invalid_index );
        CHECK( lightmap_of( no_uv ).page == 3 );
        registry.clear();
        gpu.apply( world.extract_changes() );
    }
}
