// アセットの非同期読み込み(asset<T>、mesh_assets、texture_assets)と常駐描画シーン(gpu_scene)。
// 読み込みに時間がかかる状態を偽の platform で作り、ThreadSanitizer / ASan で並行処理を確認する。

#include "support/fake_platform.h"
#include "support/fake_rhi.h"
#include "support/test_assets.h"

#include "ne/asset/asset_database.h"
#include "ne/job/job.h"
#include "ne/render/gpu_scene.h"
#include "ne/render/builtin_features.h"
#include "ne/render/mesh_assets.h"
#include "ne/render/render_pipeline.h"
#include "ne/scene/scene.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstring>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <utility>

using namespace ne;
using namespace ne::render;

namespace
{
    guid id( u64 n ) { return guid{ 0, n }; }

    // 1, 2: メッシュ / 3: マニフェストに無い / 4: 壊れたファイル / 5: マテリアルのスロット 3 つのメッシュ
    asset::asset_database create_assets( test::asset_folder& folder )
    {
        folder.add_mesh( id( 1 ) );
        folder.add_mesh( id( 2 ), 3 );
        folder.add_broken( id( 4 ), "mesh" );
        folder.add_material_mesh( id( 5 ) );
        folder.finish();
        return asset::asset_database::load( folder.path() ).value();
    }

    template <class T>
    T read( const std::vector<std::byte>& bytes, std::size_t offset )
    {
        T value;
        std::memcpy( &value, bytes.data() + offset, sizeof( T ) );
        return value;
    }

    struct asset_fixture
    {
        std::unique_ptr<job::scheduler> jobs = job::scheduler::create( { .worker_threads = 4 } ).value();
        std::unique_ptr<rhi::device> device = test::create_fake_device();
        test::fake_device& fake = test::fake( *device );
        test::asset_folder folder;
        asset::asset_database database = create_assets( folder );
        mesh_assets meshes{ *device, database, *jobs };

        asset_fixture() { test::set_file_read_delay( std::chrono::microseconds( 4000 ) ); }
        ~asset_fixture() { test::set_file_read_delay( {} ); }

        // GPU にある(作られて、まだ破棄されていない)メッシュの数
        int live_meshes()
        {
            std::scoped_lock lock( fake.mutex );
            return static_cast<int>( std::count_if( fake.buffers.begin(), fake.buffers.end(),
                                                    []( const auto& b ) { return b.second.name.ends_with( ".positions" ); } ) );
        }

        void update_until_loaded()
        {
            while( meshes.loading_count() > 0 )
            {
                meshes.update();
                std::this_thread::yield();
            }
            meshes.update();
        }
    };
}

TEST_CASE_FIXTURE( asset_fixture, "参照のコピーと破棄を、ワーカーから大量に同時に行っても参照カウントが合う" )
{
    const mesh_asset a = meshes.load( id( 1 ) );
    std::vector<mesh_asset> held( 4096 );
    for( int round = 0; round < 20; ++round )
    {
        jobs->parallel_for( static_cast<u32>( held.size() ), 16, [ & ]( job::range r, u32 ) {
            for( u32 i = r.begin; i < r.end; ++i )
            {
                held[ i ] = a;
                mesh_asset copy = held[ i ];
                (void)copy.ready();
                const mesh_asset moved = std::move( copy );
                (void)moved.get();
            }
        } );
        CHECK( meshes.ref_count( a.index() ) == 1 + held.size() );
        jobs->parallel_for( static_cast<u32>( held.size() ), 16, [ & ]( job::range r, u32 ) {
            for( u32 i = r.begin; i < r.end; ++i )
            {
                held[ i ].reset();
            }
        } );
        CHECK( meshes.ref_count( a.index() ) == 1 );
        meshes.update();
    }
}

TEST_CASE_FIXTURE( asset_fixture, "ゲームスレッドの load と、描画スレッドの update を同時に行える" )
{
    std::atomic<bool> done = false;
    std::thread render_thread( [ & ] {
        while( !done )
        {
            meshes.update();
        }
    } );

    std::mt19937 rng( 9 );
    std::vector<mesh_asset> held;
    int ready_without_buffers = 0;
    for( int i = 0; i < 20000; ++i )
    {
        held.push_back( meshes.load( id( 1 + rng() % 2 ) ) );
        if( held.size() > 8 || rng() % 3 == 0 )
        {
            held.erase( held.begin() + static_cast<long>( rng() % held.size() ) );
        }
        for( const mesh_asset& h : held )
        {
            ready_without_buffers += h.ready() && !h.get()->positions;
        }
    }
    held.clear();
    done = true;
    render_thread.join();

    update_until_loaded();
    CHECK( ready_without_buffers == 0 );
    CHECK( live_meshes() == 0 );   // 参照が無くなったので解放された
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( asset_fixture, "メッシュはマテリアルを持たず、スロットの名前だけを持つ(サブメッシュはスロットの番号を指す)" )
{
    mesh_asset slotted = meshes.load( id( 5 ) );
    update_until_loaded();
    REQUIRE( slotted.ready() );
    const gpu_mesh& mesh = *slotted.get();
    CHECK( mesh.material_slots == std::vector<std::string>{ "opaque", "masked", "double_sided" } );
    REQUIRE( mesh.submeshes.size() == 3 );
    CHECK( mesh.submeshes[ 2 ].material_index == 2u );
    CHECK( fake.textures.empty() );

    mesh_asset plain = meshes.load( id( 1 ) );
    update_until_loaded();
    CHECK( plain.get()->material_slots == std::vector<std::string>{ std::string() } );   // 名前の無いスロット 1 つ
}

TEST_CASE_FIXTURE( asset_fixture, "無い GUID と壊れたファイルは failed になる" )
{
    const mesh_asset missing = meshes.load( id( 3 ) );
    CHECK( missing.failed() );   // マニフェストに無いものはすぐに分かる
    const mesh_asset broken = meshes.load( id( 4 ) );
    update_until_loaded();
    CHECK( broken.failed() );
    CHECK( live_meshes() == 0 );
}

TEST_CASE_FIXTURE( asset_fixture, "シーンの差分を常駐描画シーンに反映すると、GPU の表が ready のメッシュのインスタンスと一致する" )
{
    test::set_file_read_delay( std::chrono::microseconds( 500 ) );

    // 常駐描画シーンの書き込みは、組み込みの ne.scene_upload のパスで行う(書き込み先を copy_dest にする)
    feature_registry registry;
    register_builtin_features( registry );
    const test::shader_folder shaders{ "ne.deform.cs" };
    std::unique_ptr<render_feature> scene_upload = registry.create( "ne.scene_upload", { *device, shaders.path() } ).value();
    rg_resource_pool pool( *device );
    render_graph graph( *device, pool );
    rg_blackboard blackboard( graph );

    scene::scene world;
    entt::registry& entities = world.registry();
    gpu_scene gpu( *device, {} );
    std::mt19937 rng( 5 );
    std::vector<entt::entity> alive;
    const u64 mesh_ids[] = { 1, 2, 4 };   // 4 は読み込みに失敗する
    const auto random_mesh = [ & ] { return meshes.load( id( mesh_ids[ rng() % 3 ] ) ); };
    const auto spawn = [ & ] {
        const entt::entity e = entities.create();
        scene::transform t;
        t.position = glm::vec3( static_cast<float>( static_cast<int>( rng() % 40 ) - 20 ), 0, static_cast<float>( static_cast<int>( rng() % 40 ) - 20 ) );
        entities.emplace<scene::transform>( e, t );
        entities.emplace<scene::mesh_renderer>( e, random_mesh() );
        alive.push_back( e );
    };
    const auto destroy_where = [ & ]( auto&& predicate ) {
        for( std::size_t i = 0; i < alive.size(); )
        {
            if( predicate( alive[ i ] ) )
            {
                entities.destroy( alive[ i ] );
                alive[ i ] = alive.back();
                alive.pop_back();
            }
            else
            {
                ++i;
            }
        }
    };
    const auto uses_mesh_2 = [ & ]( entt::entity e ) {
        const auto* renderer = entities.try_get<scene::mesh_renderer>( e );
        return renderer && renderer->mesh.id() == id( 2 );
    };

    // GPU の表から、カリングなしで描かれる (エンティティ, メッシュ) の組を求める(instance_cull.hlsl と同じ手順)
    const auto drawn_on_gpu = [ & ] {
        std::multiset<std::pair<entt::entity, u64>> drawn;
        const gpu_scene::draw_tables t = gpu.tables();
        if( t.instance_count == 0 )
        {
            return drawn;
        }
        const auto& instance_meshes = fake.buffers.at( t.instance_meshes.value() ).data;
        const auto& mesh_draws = fake.buffers.at( t.mesh_draws.value() ).data;
        const auto& groups = fake.buffers.at( t.groups.value() ).data;
        for( u32 i = 0; i < t.instance_count; ++i )
        {
            const u32 mesh = read<u32>( instance_meshes, i * 4 ) & ( ( 1u << shader::instance_mesh_bits ) - 1 );
            const auto range = read<shader::mesh_draws>( mesh_draws, mesh * sizeof( shader::mesh_draws ) );
            for( u32 g = range.first_group; g < range.first_group + range.group_count; ++g )   // 描画グループは ready のメッシュだけ
            {
                const gpu_mesh& uploaded = *gpu.meshes()[ mesh ].mesh.get();
                const auto group = read<shader::draw_group>( groups, g * sizeof( shader::draw_group ) );
                CHECK( group.positions == device->bindless_index( uploaded.positions ) );
                CHECK( group.index_buffer == std::bit_cast<shader::uint4>( device->index_buffer_view( uploaded.indices ) ) );
                drawn.insert( { gpu.instances()[ i ].entity, gpu.meshes()[ mesh ].mesh.id().low } );
            }
        }
        return drawn;
    };
    // GPU 上のインスタンスのバッファ(5 本)が CPU 側のコピーと同じか(upload() は変わったバッファの範囲だけ送る)
    const auto same_bytes = [ & ]( rhi::buffer_handle buffer, const auto& values ) {
        const auto& bytes = fake.buffers.at( buffer.value() ).data;
        const std::size_t size = values.size() * sizeof( values[ 0 ] );
        return bytes.size() >= size && std::memcmp( bytes.data(), values.data(), size ) == 0;
    };
    const auto gpu_matches_copies = [ & ] {
        const gpu_scene::draw_tables t = gpu.tables();
        if( t.instance_count == 0 )
        {
            return true;
        }
        std::vector<u32> mesh_indices;
        for( const gpu_scene::instance& x : gpu.instances() )
        {
            mesh_indices.push_back( x.mesh_index | ( x.flags << shader::instance_mesh_bits ) );
        }
        return same_bytes( t.instances, gpu.instance_data() ) && same_bytes( t.previous_worlds, gpu.previous_worlds() ) &&
               same_bytes( t.instance_meshes, mesh_indices ) && same_bytes( t.instance_deforms, gpu.instance_deforms() ) &&
               same_bytes( t.instance_lightmaps, gpu.instance_lightmaps() );
    };
    const auto ready_in_scene = [ & ] {
        std::multiset<std::pair<entt::entity, u64>> expected;
        for( const auto [ e, t, renderer ] : entities.view<scene::transform, scene::mesh_renderer>().each() )
        {
            if( renderer.mesh.ready() )
            {
                for( std::size_t s = 0; s < renderer.mesh.get()->submeshes.size(); ++s )
                {
                    expected.insert( { e, renderer.mesh.id().low } );
                }
            }
        }
        return expected;
    };
    const auto used_meshes = [ & ] {
        std::set<u64> used;
        for( const auto [ e, renderer ] : entities.view<scene::mesh_renderer>().each() )
        {
            if( renderer.mesh.ready() )
            {
                used.insert( renderer.mesh.id().low );
            }
        }
        return used;
    };

    for( int i = 0; i < 300; ++i )
    {
        spawn();
    }
    int mismatched_frames = 0;
    int stale_frames = 0;   // GPU のインスタンスのバッファがコピーと違ったフレーム
    for( int frame = 0; frame < 400; ++frame )
    {
        const bool quiet = frame >= 300 || ( frame >= 100 && frame % 100 <= 2 );   // 解放の確認中と最後は変化させない
        const int operations = quiet ? 0 : static_cast<int>( rng() % 30 );
        for( int k = 0; k < operations && !alive.empty(); ++k )
        {
            const entt::entity e = alive[ rng() % alive.size() ];
            switch( rng() % 5 )
            {
            case 0: spawn(); break;
            case 1: destroy_where( [ & ]( entt::entity x ) { return x == e; } ); break;
            case 2: entities.patch<scene::transform>( e, []( scene::transform& t ) { t.position.y += 1.0f; } ); break;
            case 3: entities.emplace_or_replace<scene::mesh_renderer>( e, random_mesh() ); break;
            case 4: entities.remove<scene::mesh_renderer>( e ); break;
            }
        }
        if( frame == 100 || frame == 200 )
        {
            destroy_where( uses_mesh_2 );   // 2 フレーム後には解放され、後でまた読み込まれる
        }

        meshes.update();
        gpu.apply( world.extract_changes() );

        graph.reset();
        blackboard.reset();
        render_view view;
        view.parameters.set( scene_source{ .scene = &gpu } );
        scene_upload->build( graph, blackboard, view );
        rhi::command_context& commands = device->begin_frame();
        REQUIRE( graph.compile() );
        graph.execute( commands );
        device->end_frame();

        if( frame == 102 || frame == 202 )
        {
            CHECK( used_meshes().count( 2 ) == 0 );
            CHECK( live_meshes() == static_cast<int>( used_meshes().size() ) );
        }

        // 描かれるものは必ず ready。読み込み中のものが無ければ一致する
        // (このフレームの update() の後に読み終わったものは、次のフレームまで描かれない)
        const auto drawn = drawn_on_gpu();
        const auto expected = ready_in_scene();
        CHECK( std::all_of( drawn.begin(), drawn.end(), [ & ]( const auto& x ) { return expected.count( x ) > 0; } ) );
        mismatched_frames += meshes.loading_count() == 0 && drawn != expected;
        stale_frames += !gpu_matches_copies();
    }
    CHECK( mismatched_frames == 0 );
    CHECK( stale_frames == 0 );
    CHECK( fake.errors.empty() );   // 書き込み先は必ず copy_dest だった

    meshes.update();
    gpu.apply( world.extract_changes() );
    meshes.update();
    CHECK( live_meshes() == static_cast<int>( used_meshes().size() ) );   // 生きているメッシュ = 参照されているメッシュ

    entities.clear();
    gpu.apply( world.extract_changes() );
    graph.reset();
}

TEST_CASE_FIXTURE( asset_fixture, "前のフレームのワールド行列は、動いたフレームに動く前の行列、止まった次のフレームに今の行列になる" )
{
    scene::scene world;
    gpu_scene gpu( *device, {} );
    entt::registry& entities = world.registry();
    const mesh_asset mesh = meshes.load( id( 1 ) );

    const auto create = [ & ]( float x ) {
        const entt::entity e = entities.create();
        entities.emplace<scene::transform>( e, scene::transform{ .position = glm::vec3( x, 0.0f, 0.0f ) } );
        entities.emplace<scene::mesh_renderer>( e, mesh );
        return e;
    };
    const auto move = [ & ]( entt::entity e, float x ) {
        entities.patch<scene::transform>( e, [ & ]( scene::transform& t ) { t.position.x = x; } );
    };
    const auto previous_x = [ & ]( entt::entity e ) {
        const auto it = std::ranges::find( gpu.instances(), e, &gpu_scene::instance::entity );
        REQUIRE( it != gpu.instances().end() );
        return gpu.previous_worlds()[ static_cast<std::size_t>( it - gpu.instances().begin() ) ].rows[ 0 ][ 3 ];
    };

    const entt::entity a = create( 1.0f );
    const entt::entity b = create( 2.0f );
    const entt::entity c = create( 3.0f );
    gpu.apply( world.extract_changes() );
    CHECK( previous_x( a ) == 1.0f );   // 新しいインスタンスは動いていない
    CHECK( previous_x( c ) == 3.0f );

    move( a, 10.0f );
    gpu.apply( world.extract_changes() );
    CHECK( previous_x( a ) == 1.0f );   // 動いたフレーム: 動く前

    move( a, 20.0f );
    gpu.apply( world.extract_changes() );
    CHECK( previous_x( a ) == 10.0f );   // 続けて動く: 1 つ前のフレーム

    gpu.apply( world.extract_changes() );
    CHECK( previous_x( a ) == 20.0f );   // 止まった: 今と同じ

    // 削除で末尾のインスタンス(c)が空いたスロットへ移っても、前のフレームの行列が付いてくる
    move( c, 30.0f );
    gpu.apply( world.extract_changes() );
    entities.destroy( b );
    gpu.apply( world.extract_changes() );
    CHECK( previous_x( c ) == 30.0f );
    CHECK( previous_x( a ) == 20.0f );
}

TEST_CASE_FIXTURE( asset_fixture, "upload() は変わったバッファの、変わったスロットだけを送り、GPU の内容は CPU 側のコピーと同じになる" )
{
    scene::scene world;
    gpu_scene gpu( *device, {} );
    entt::registry& entities = world.registry();
    const mesh_asset mesh = meshes.load( id( 1 ) );
    update_until_loaded();

    // 書く先を copy_dest にして upload() し、update_buffer で書いたバッファ(fake の名前 B<番号>)を数える
    const auto upload = [ & ] {
        std::vector<rhi::resource_barrier> to_copy;
        std::vector<rhi::resource_barrier> to_common;
        gpu.upload_targets( [ & ]( rhi::buffer_handle b ) {
            to_copy.push_back( rhi::resource_barrier::transition( b, rhi::resource_state::common, rhi::resource_state::copy_dest ) );
            to_common.push_back( rhi::resource_barrier::transition( b, rhi::resource_state::copy_dest, rhi::resource_state::common ) );
        } );
        fake.log.clear();
        rhi::command_context& commands = device->begin_frame();
        commands.barriers( to_copy );
        gpu.upload( commands );
        commands.barriers( to_common );
        device->end_frame();
    };
    const auto updates = [ & ]( rhi::buffer_handle buffer ) { return fake.count( "update B" + std::to_string( buffer.value() ) ); };
    const auto same_bytes = [ & ]( rhi::buffer_handle buffer, const auto& values ) {
        const auto& bytes = fake.buffers.at( buffer.value() ).data;
        return std::memcmp( bytes.data(), values.data(), values.size() * sizeof( values[ 0 ] ) ) == 0;
    };
    const auto gpu_matches_copies = [ & ] {
        const gpu_scene::draw_tables t = gpu.tables();
        std::vector<u32> mesh_indices;
        for( const gpu_scene::instance& x : gpu.instances() )
        {
            mesh_indices.push_back( x.mesh_index | ( x.flags << shader::instance_mesh_bits ) );
        }
        return same_bytes( t.instances, gpu.instance_data() ) && same_bytes( t.previous_worlds, gpu.previous_worlds() ) &&
               same_bytes( t.instance_meshes, mesh_indices ) && same_bytes( t.instance_deforms, gpu.instance_deforms() ) &&
               same_bytes( t.instance_lightmaps, gpu.instance_lightmaps() );
    };
    const auto create = [ & ]( float x ) {
        const entt::entity e = entities.create();
        entities.emplace<scene::transform>( e, scene::transform{ .position = glm::vec3( x, 0.0f, 0.0f ) } );
        entities.emplace<scene::mesh_renderer>( e, scene::mesh_renderer{ .mesh = mesh, .static_object = true } );
        return e;
    };
    const auto frame = [ & ] {
        meshes.update();
        gpu.apply( world.extract_changes() );
        upload();
        CHECK( gpu_matches_copies() );
    };

    std::vector<entt::entity> created;
    for( int i = 0; i < 8; ++i )
    {
        created.push_back( create( static_cast<float>( i ) ) );
    }
    frame();
    const gpu_scene::draw_tables t = gpu.tables();
    CHECK( updates( t.instances ) == 1 );   // 最初は全体を 1 回ずつ
    CHECK( updates( t.instance_lightmaps ) == 1 );

    // 動かしたフレーム: 行列(instances)だけ。離れた 2 つは 2 回、隣り合う 2 つは 1 回にまとめる
    for( const std::size_t i : { std::size_t( 1 ), std::size_t( 2 ), std::size_t( 6 ) } )
    {
        entities.patch<scene::transform>( created[ i ], []( scene::transform& x ) { x.position.y = 5.0f; } );
    }
    frame();
    CHECK( updates( t.instances ) == 2 );
    CHECK( updates( t.previous_worlds ) == 0 );
    CHECK( updates( t.instance_meshes ) == 0 );
    CHECK( updates( t.instance_deforms ) == 0 );
    CHECK( updates( t.instance_lightmaps ) == 0 );

    // 止まった次のフレーム: 前のフレームの行列だけ
    frame();
    CHECK( updates( t.instances ) == 0 );
    CHECK( updates( t.previous_worlds ) == 2 );

    // 何も変わらないフレーム: 何も送らない
    frame();
    CHECK( fake.count( "update B" ) == 0 );

    // ライトマップの割り当てを変えたら instance_lightmaps も送る
    entities.emplace<scene::lightmap_instance>( created[ 3 ], scene::lightmap_instance{ .page = 2 } );
    frame();
    CHECK( updates( t.instance_lightmaps ) == 1 );
    CHECK( gpu.instance_lightmaps()[ *gpu.find_instance( created[ 3 ] ) ].page == 2 );
    frame();

    // 先頭のスロットを消すと末尾が空いた所へ移る: そのスロットはすべてのバッファを送る
    entities.destroy( gpu.instances().front().entity );
    frame();
    CHECK( updates( t.instance_meshes ) == 1 );
    CHECK( updates( t.instance_lightmaps ) == 1 );
    CHECK( fake.errors.empty() );   // 書く先は必ず copy_dest だった

    entities.clear();
    gpu.apply( world.extract_changes() );
}
