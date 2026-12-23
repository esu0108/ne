// 浅水方程式の水の GPU 版(terrain::gpu_shallow_water)を偽の rhi で: 送るもの、段のディスパッチ、読み戻した状態で眠る・起きる・タイルを広げる、
// 枠を増やすときのコピー、初めの水深と読み戻し。計算そのものは本物の GPU のテスト(tests/gpu/shallow_water_gpu_tests.cpp)で CPU 版と比べる
#include "support/fake_rhi.h"

#include "ne/render/render_graph.h"
#include "ne/rhi/device.h"
#include "ne/rhi/unique_handle.h"
#include "ne/terrain/gpu_shallow_water.h"
#include "ne/terrain/height_field.h"

#include "interop/shallow_water.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <array>
#include <glm/glm.hpp>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>

using namespace ne;

namespace
{
    struct water_fixture
    {
        std::unique_ptr<rhi::device> device = test::create_fake_device();
        test::fake_device& fake = test::fake( *device );
        render::rg_resource_pool pool{ *device };
        std::array<rhi::unique_pipeline, 9> pipelines;
        terrain::shallow_water_pipelines handles;
        rhi::unique_buffer heights;

        water_fixture()
        {
            constexpr std::array<std::string_view, 9> names = { "ne.shallow_water_reset.cs", "ne.shallow_water_copy.cs",  "ne.shallow_water_faces.cs", "ne.shallow_water_limit.cs",
                                                                "ne.shallow_water_apply.cs", "ne.shallow_water_depth.cs", "ne.shallow_water_falls.cs",
                                                                "ne.shallow_water_wet.cs",   "ne.shallow_water_shore.cs" };
            const std::array<std::byte, 4> code{};
            for( std::size_t i = 0; i < names.size(); ++i )
            {
                pipelines[ i ] = rhi::adopt( *device, device->create_compute_pipeline( { .compute_shader = code, .debug_name = names[ i ] } ) ).value();
            }
            handles = { pipelines[ 0 ].get(), pipelines[ 1 ].get(), pipelines[ 2 ].get(), pipelines[ 3 ].get(), pipelines[ 4 ].get(), pipelines[ 5 ].get(),
                        pipelines[ 6 ].get(), pipelines[ 7 ].get(), pipelines[ 8 ].get() };
        }

        void make_heights( u32 samples )
        {
            heights = rhi::adopt( *device, device->create_buffer( { .size = u64( samples ) * samples * 8u,
                                                                   .debug_name = "heights" } ) )
                          .value();
        }

        // 1 フレーム(seconds 秒)。before は記録の前に呼ぶ(偽の GPU のバッファを書き換える)
        template <typename Before>
        u32 frame( terrain::gpu_shallow_water& water, float seconds, Before&& before )
        {
            rhi::command_context& commands = device->begin_frame();
            render::render_graph graph( *device, pool );
            const u32 steps = water.add_passes( graph, graph.import_buffer( "heights", heights.get() ), seconds, handles );
            before();
            REQUIRE( graph.compile() );
            graph.execute( commands );
            device->end_frame();
            return steps;
        }

        u32 frame( terrain::gpu_shallow_water& water, float seconds )
        {
            return frame( water, seconds, [] {} );
        }

        rhi::device::impl::buffer_record* buffer( std::string_view name )
        {
            for( auto& [ handle, record ] : fake.buffers )
            {
                if( record.name == name )
                {
                    return &record;
                }
            }
            return nullptr;
        }

        template <typename T>
        T read( std::string_view name, std::size_t index )
        {
            const auto* record = buffer( name );
            REQUIRE( record != nullptr );
            T value{};
            std::memcpy( &value, record->data.data() + index * sizeof( T ), sizeof( T ) );
            return value;
        }

        // 偽の GPU の状態のバッファの全部の枠を wet にする(本物なら depth の段が書く)
        void make_all_wet()
        {
            for( auto& [ handle, status ] : fake.buffers )
            {
                if( status.name != "ne.shallow_water.status" )
                {
                    continue;
                }
                for( std::size_t offset = 0; offset < status.data.size(); offset += sizeof( shader::shallow_water_tile_status ) )
                {
                    shader::shallow_water_tile_status s{};
                    s.wet = 1;
                    s.max_depth = 0.5f;
                    std::memcpy( status.data.data() + offset, &s, sizeof( s ) );
                }
            }
        }

        int dispatches() const { return fake.count( "dispatch " ); }
    };

    terrain::height_field flat_field( u32 cells )
    {
        return terrain::height_field( { .cells_x = cells, .cells_z = cells, .spacing = 2.0f } );
    }
}

TEST_CASE_FIXTURE( water_fixture, "gpu_shallow_water: 湧く所のタイルとその周りを持ち、新しい枠を水の無い状態にしてから、1 ステップ分の時間がたまったら 5 つの段を進める" )
{
    make_heights( 65 );
    terrain::gpu_shallow_water water( *device, 65, 65, 2.0f );   // タイル 3 × 3
    const terrain::water_source source{ .x = 10, .z = 10, .flow = 1.0f };
    water.set_sources( std::span( &source, 1 ) );
    CHECK( frame( water, 0.2f ) == 0u );   // 1 ステップ(浅いので max_step の 0.5 秒)に足りない: ためる
    CHECK( frame( water, 0.3f ) == 1u );   // たまった
    CHECK( water.tiles().live().size() == 4u );   // タイル 0 と周り(1、3、4)
    CHECK( water.statistics().awake == 4u );
    CHECK( fake.count( "dispatch 4 1 1" ) == 9 );   // reset + 5 段 + 滝の面を探す + 描く側のための値(wet・shore)
    CHECK( fake.last_constant_buffers.contains( "ne.shallow_water_depth.cs" ) );
    shader::shallow_water_constants constants{};
    std::memcpy( &constants, fake.last_constant_buffers.find( "ne.shallow_water_depth.cs" )->second.data(), sizeof( constants ) );
    CHECK( constants.dt == doctest::Approx( 0.5f ) );
    CHECK( constants.count == 4u );
    CHECK( constants.samples_x == 65u );
    CHECK( constants.tiles_x == 3u );
    CHECK( constants.fixed == shader::invalid_index );

    // タイルの表と湧く所
    CHECK( read<u32>( "ne.shallow_water.tiles", 0 ) == water.tiles().slot( 0 ) );
    CHECK( read<u32>( "ne.shallow_water.tiles", 2 ) == shader::shallow_water_no_slot );
    CHECK( read<u32>( "ne.shallow_water.source_ranges", 0 ) == 0u );
    CHECK( read<u32>( "ne.shallow_water.source_ranges", 1 ) == 1u );
    const auto placed = read<shader::shallow_water_source>( "ne.shallow_water.sources", 0 );
    CHECK( placed.cell == 10u * 32u + 10u );
    CHECK( placed.flow == 1.0f );
    CHECK( fake.errors.empty() );

    // 1 フレームに max_steps_per_frame まで。足りなければ遅れを数える
    CHECK( frame( water, 100.0f ) == terrain::gpu_shallow_water::max_steps_per_frame );   // 追いつけない分は捨てる
    CHECK( water.statistics().behind == 1u );
    CHECK( water.statistics().lost_time > 90.0 );
    CHECK( frame( water, 0.0f ) == 0u );   // 止めている間は進めない
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( water_fixture, "gpu_shallow_water: 読み戻した状態で眠り(表にフラグ、ディスパッチしない)、wake() で起きる" )
{
    make_heights( 65 );
    terrain::gpu_shallow_water water( *device, 65, 65, 2.0f, { .sleep = { .sleep_after = 2.0f } } );
    const terrain::water_source source{ .x = 10, .z = 10, .flow = 1.0f };
    water.set_sources( std::span( &source, 1 ) );
    // 偽の GPU は何も書かない: 変わる速さ 0 のまま、遅れて読み戻す
    CHECK( frame( water, 0.5f ) == 1u );
    REQUIRE( water.tiles().awake_count() == 4u );
    {
        // 調べる用の状態: 持っているタイルごと(番号の昇順)。湧く所のタイルにフラグ
        const std::vector<terrain::water_tile_report> report = water.tiles().report();
        REQUIRE( report.size() == 4u );
        CHECK( report[ 0 ].tile == 0u );
        CHECK( report[ 0 ].source );
        CHECK( !report[ 1 ].source );
        CHECK( report[ 0 ].awake );
    }
    for( int i = 0; i < 10 && water.tiles().awake_count() > 0; ++i )
    {
        frame( water, 0.5f );
    }
    REQUIRE( water.tiles().awake_count() == 0u );
    CHECK( !water.tiles().report()[ 0 ].awake );
    CHECK( water.tiles().report()[ 0 ].calm >= 2.0f );
    const int before = dispatches();
    CHECK( frame( water, 0.5f ) == 0u );
    CHECK( dispatches() == before );   // 全部眠っている
    CHECK( ( read<u32>( "ne.shallow_water.tiles", 0 ) & shader::shallow_water_asleep ) != 0u );

    water.wake( { 0, 0, 4, 4 } );   // タイル 0 とその周り
    CHECK( frame( water, 0.5f ) == 1u );
    CHECK( water.statistics().awake == 4u );
    CHECK( ( read<u32>( "ne.shallow_water.tiles", 0 ) & shader::shallow_water_asleep ) == 0u );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( water_fixture, "gpu_shallow_water: 読み戻した wet でタイルを広げ、枠が足りなければ大きくして前の中身をコピーする" )
{
    make_heights( 513 );
    terrain::gpu_shallow_water water( *device, 513, 513, 2.0f );   // タイル 17 × 17
    const terrain::water_source source{ .x = 256, .z = 256, .flow = 1.0f };
    water.set_sources( std::span( &source, 1 ) );
    frame( water, 0.5f );
    CHECK( water.statistics().slots == 64u );
    for( int i = 0; i < 12; ++i )
    {
        frame( water, 0.5f, [ & ] { make_all_wet(); } );
    }
    CHECK( water.tiles().live().size() > 64u );
    CHECK( water.statistics().slots >= water.tiles().slot_capacity() );
    CHECK( fake.find_prefix( "copy " ) != std::string::npos );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( water_fixture, "gpu_shallow_water: fill_from の水深を枠へ送り、海のサンプルは持たない。request_capture で読み戻す" )
{
    make_heights( 65 );
    terrain::height_field field = flat_field( 64 );
    field.modify_water( { 0, 0, 65, 65 }, []( u32 x, u32, float& w ) { w = x < 20 ? 1.5f : terrain::no_water; } );
    terrain::gpu_shallow_water water( *device, 65, 65, 2.0f );
    std::vector<u8> sea( 65 * 65, 0 );
    for( u32 z = 0; z < 65; ++z )
    {
        for( u32 x = 0; x < 3; ++x )
        {
            sea[ z * 65 + x ] = 1;   // 西の縁の 3 列は海
        }
    }
    water.set_fixed( sea, 1.5f );
    water.fill_from( field );
    water.request_capture();
    frame( water, 0.0f );   // 進めずに送るだけ
    CHECK( fake.has( "dispatch 6 1 1" ) );   // reset: 水のタイル 3 つ(x < 20)と周り 3 つ
    // 初めの水深と海かどうかの表は初期データ付きのバッファで送る(フレームの一時領域 8 MB は地図全体の水に足りない)
    REQUIRE( buffer( "ne.shallow_water.fill" ) != nullptr );
    CHECK( buffer( "ne.shallow_water.fill" )->data.size() == 3u * 32u * 32u * 4u );
    device->wait_idle();
    const std::optional<std::vector<float>> depth = water.take_capture( true );
    REQUIRE( depth.has_value() );
    CHECK( ( *depth )[ 10 * 65 + 1 ] == 0.0f );    // 海
    CHECK( ( *depth )[ 10 * 65 + 5 ] == 1.5f );
    CHECK( ( *depth )[ 40 * 65 + 19 ] == 1.5f );
    CHECK( ( *depth )[ 40 * 65 + 20 ] == 0.0f );
    CHECK( ( *depth )[ 64 * 65 + 5 ] == 1.5f );    // タイル 2 段目(z = 64)
    CHECK( read<u32>( "ne.shallow_water.fixed", 0 ) == 0b111u );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( water_fixture, "gpu_shallow_water: 海岸のタイル(海のサンプルから、描く側が水を探す範囲以内)は、水が無くても持つ。周りは持たない" )
{
    make_heights( 97 );
    terrain::gpu_shallow_water water( *device, 97, 97, 2.0f );   // タイル 4 × 4(最後の列と行はサンプル 1 つ)
    water.set_drawn_water( { .shore_radius = 3 } );
    std::vector<u8> sea( 97 * 97, 0 );
    for( u32 z = 0; z < 25; ++z )
    {
        sea[ z * 97 + 30 ] = 1;   // タイル 0 の東の縁の近く(x = 30)。3 サンプル先(x = 33)は隣のタイル 1
    }
    water.set_fixed( sea, 1.5f );
    frame( water, 0.0f );
    const terrain::water_tiles& tiles = water.tiles();
    CHECK( tiles.slot( 0 ) != terrain::water_tiles::no_slot );
    CHECK( tiles.slot( 1 ) != terrain::water_tiles::no_slot );
    CHECK( tiles.slot( 2 ) == terrain::water_tiles::no_slot );   // 海から遠い
    CHECK( tiles.slot( 4 ) == terrain::water_tiles::no_slot );   // 海は z < 25 まで(3 サンプル先でも z = 27)
    CHECK( tiles.live().size() == 2u );
    CHECK( water.statistics().shore_tiles == 2u );   // 新しく持ったタイルの、描く側のための値を作る

    // 探す範囲を広げると、届くタイルが増える
    water.set_drawn_water( { .shore_radius = 12 } );
    frame( water, 0.0f );
    CHECK( tiles.slot( 4 ) != terrain::water_tiles::no_slot );   // z = 24 + 12 = 36 は次の行
    CHECK( tiles.slot( 5 ) != terrain::water_tiles::no_slot );
    CHECK( tiles.live().size() == 4u );
}

TEST_CASE_FIXTURE( water_fixture, "gpu_shallow_water: 水深のスナップショット(ゲームの判定用)は、計算したタイルを読み戻して作り、変わらないタイルは前のスナップショットと共有する" )
{
    make_heights( 65 );
    terrain::height_field field = flat_field( 64 );
    field.modify_water( { 0, 0, 65, 65 }, []( u32 x, u32, float& w ) { w = x < 20 ? 1.5f : terrain::no_water; } );
    terrain::gpu_shallow_water water( *device, 65, 65, 2.0f );
    std::vector<u8> sea( 65 * 65, 0 );
    for( u32 z = 0; z < 65; ++z )
    {
        sea[ z * 65 ] = 1;   // 西の縁の 1 列は海
    }
    water.set_fixed( sea, 1.5f );
    water.fill_from( field );
    water.snapshot_settings().interval = 4;
    CHECK( water.snapshot() == nullptr );
    frame( water, 0.0f );   // 読み戻すコピーを記録する
    CHECK( water.snapshot() == nullptr );   // GPU がまだ終えていない
    for( u32 i = 0; i < rhi::frames_in_flight; ++i )
    {
        frame( water, 0.0f );
    }
    const std::shared_ptr<const terrain::water_snapshot> first = water.snapshot();
    REQUIRE( first != nullptr );
    CHECK( first->depth( 5, 10 ) == 1.5f );
    CHECK( first->depth( 25, 10 ) == 0.0f );
    CHECK( first->wet( 5, 10, 0.0f ) );
    CHECK_FALSE( first->wet( 25, 10, 0.0f ) );
    CHECK( first->fixed( 0, 10 ) );
    CHECK( first->level( 0, 10, 0.0f ) == 1.5f );   // 海は水面を保つ高さ
    CHECK( first->tile_at( 1 ) == nullptr );         // 水の無いタイルは持たない(x 32〜63)
    // 計算しなければ読み戻さない(新しいスナップショットを作らない)
    for( u32 i = 0; i < 8; ++i )
    {
        frame( water, 0.0f );
    }
    CHECK( water.snapshot() == first );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( water_fixture, "gpu_shallow_water: 作り直した水際の値の動きをタイルごとに足し、見た目に出るだけたまったら知らせる" )
{
    make_heights( 161 );
    terrain::gpu_shallow_water water( *device, 161, 161, 2.0f );   // タイル 6 × 6
    water.fall_settings().interval = 0;
    water.set_drawn_water( { .shore_radius = 4, .interval = 1 } );
    const terrain::water_source source{ .x = 80, .z = 80, .flow = 1.0f };   // タイル 14 と周り 8 つ
    water.set_sources( std::span( &source, 1 ) );
    // 偽の GPU の状態: 枠 slot の shore_moved(本物なら shore の段が書く)
    const auto move = [ & ]( u32 slot, float amount ) {
        const std::size_t at = slot * sizeof( shader::shallow_water_tile_status ) + offsetof( shader::shallow_water_tile_status, shore_moved );
        for( auto& [ handle, record ] : fake.buffers )
        {
            if( record.name == "ne.shallow_water.status" && record.data.size() >= at + sizeof( float ) )
            {
                std::memcpy( record.data.data() + at, &amount, sizeof( amount ) );
            }
        }
    };
    for( int i = 0; i < 4; ++i )
    {
        frame( water, 0.5f );
    }
    u64 cursor = 0;
    std::vector<u32> moved;
    water.shore_moved_since( cursor, moved );
    CHECK( moved.empty() );   // 動いていない(起きていても知らせない)
    REQUIRE( water.tiles().awake_count() == 9u );

    // 小さい動き(0.3)は、たまって 1 に届いてから知らせる(1 つのタイルだけ)
    move( water.tiles().slot( 14 ), 0.3f );
    int frames = 0;
    while( moved.empty() && frames < 20 )
    {
        frame( water, 0.5f );
        ++frames;
        water.shore_moved_since( cursor, moved );
    }
    CHECK( frames >= 4 );
    CHECK( frames < 20 );
    CHECK( moved == std::vector<u32>{ 14u } );
    const u64 told = cursor;
    moved.clear();
    water.shore_moved_since( cursor, moved );
    CHECK( moved.empty() );   // 読んだ分は返さない
    CHECK( cursor == told );
    u64 other = 0;            // 別の読む側は、自分の cursor から
    water.shore_moved_since( other, moved );
    CHECK( moved == std::vector<u32>{ 14u } );
    for( const terrain::water_tile_report& r : water.report() )
    {
        CHECK( r.shore_moves == ( r.tile == 14u ? 1u : 0u ) );
    }

    // 計算を作り直しても、古い cursor より後の番号になる
    terrain::gpu_shallow_water again( *device, 161, 161, 2.0f );
    again.fall_settings().interval = 0;
    again.set_sources( std::span( &source, 1 ) );
    frame( again, 0.5f );
    move( again.tiles().slot( 14 ), shader::shallow_water_shore_replaced );
    moved.clear();
    for( int i = 0; i < 12; ++i )
    {
        frame( again, 0.5f );
    }
    again.shore_moved_since( cursor, moved );
    CHECK( std::ranges::find( moved, 14u ) != moved.end() );
    CHECK( fake.errors.empty() );
}

TEST_CASE( "water_snapshot_builder: 前のスナップショットのタイルを共有し、変えたタイルだけを入れ替える。浅いタイルと消したタイルは持たない" )
{
    terrain::water_snapshot_builder first( 65, 40, 0.01f );   // タイル 3 × 2
    std::vector<float> deep( 32 * 32, 0.0f );
    deep[ 3 * 32 + 4 ] = 0.5f;
    first.set_tile( 0, deep );
    first.set_tile( 1, std::vector<float>( 32 * 32, 0.005f ) );   // 全部 wet_depth より浅い
    first.set_tile( 4, std::vector<float>( 32 * 32, 0.2f ) );
    std::vector<u32> fixed_bits( ( 65 * 40 + 31 ) / 32, 0u );
    fixed_bits[ 0 ] = 1u;   // サンプル (0, 0) は海
    first.set_fixed( std::make_shared<const std::vector<u32>>( fixed_bits ), 2.0f );
    const std::shared_ptr<const terrain::water_snapshot> a = first.finish( 1 );
    REQUIRE( a->tile_count() == 6u );
    CHECK( a->version() == 1u );
    CHECK( a->depth( 4, 3 ) == 0.5f );
    CHECK( a->tile_at( 1 ) == nullptr );
    CHECK( a->depth( 40, 0 ) == 0.0f );
    CHECK( a->wet( 4, 3, 0.0f ) );
    CHECK( a->fixed( 0, 0 ) );
    CHECK( a->level( 0, 0, 1.0f ) == 2.0f );
    CHECK( a->level( 0, 0, 3.0f ) == 3.0f );   // 地面が海面より高い
    CHECK( a->depth( 100, 0 ) == 0.0f );       // 範囲の外

    terrain::water_snapshot_builder second( 65, 40, 0.01f, a.get() );
    second.clear_tile( 4 );
    const std::shared_ptr<const terrain::water_snapshot> b = second.finish( 2 );
    CHECK( b->tile_at( 0 ) == a->tile_at( 0 ) );   // 同じタイルを共有する
    CHECK( b->tile_at( 4 ) == nullptr );
    CHECK( a->tile_at( 4 ) != nullptr );          // 前のスナップショットは変わらない
    CHECK( b->fixed( 0, 0 ) );
}

TEST_CASE( "merge_fall_faces: 流れの向きに続く面は 1 つの滝(落差は合計)、横に並ぶ面は幅を足す(単位幅の流量は上端の面の平均)" )
{
    using terrain::water_fall_face;
    // +x へ落ちる面: z = 10〜12 の 3 列が x = 5 で落ち、z = 11 はさらに x = 6 でも落ちる。離れた z = 20 は別の滝。−z へ落ちる面 1 つ
    const std::vector<water_fall_face> faces = {
        { .x = 5, .z = 10, .direction = 0, .top = 10.0f, .drop = 2.0f, .flow = 0.1f }, { .x = 5, .z = 11, .direction = 0, .top = 10.2f, .drop = 2.0f, .flow = 0.2f },
        { .x = 6, .z = 11, .direction = 0, .top = 8.2f, .drop = 3.0f, .flow = 0.9f },  { .x = 5, .z = 12, .direction = 0, .top = 10.4f, .drop = 2.5f, .flow = 0.3f },
        { .x = 5, .z = 20, .direction = 0, .top = 7.0f, .drop = 1.6f },  { .x = 30, .z = 40, .direction = 3, .top = 4.0f, .drop = 2.0f } };
    const std::vector<terrain::waterfall> falls = terrain::merge_fall_faces( faces, { 100.0f, 200.0f }, 2.0f );
    REQUIRE( falls.size() == 3u );
    const terrain::waterfall& wide = falls[ 0 ];
    CHECK( wide.width == 6.0f );
    CHECK( wide.height == 5.0f );   // 続いた z = 11 の落差 2 + 3
    CHECK( wide.run == 2.0f );
    CHECK( wide.top.x == doctest::Approx( 100.0f + 5.5f * 2.0f ) );
    CHECK( wide.top.z == doctest::Approx( 200.0f + 11.0f * 2.0f ) );
    CHECK( wide.top.y == doctest::Approx( 10.2f ) );
    CHECK( wide.direction == glm::vec2( 1.0f, 0.0f ) );
    CHECK( wide.flow == doctest::Approx( 0.2f ) );   // 上端の 3 面(0.1・0.2・0.3)の平均
    CHECK( falls[ 1 ].width == 2.0f );
    CHECK( falls[ 1 ].run == 0.0f );
    CHECK( falls[ 2 ].direction == glm::vec2( 0.0f, -1.0f ) );
    CHECK( falls[ 2 ].top.z == doctest::Approx( 200.0f + 39.5f * 2.0f ) );
}

TEST_CASE_FIXTURE( water_fixture, "gpu_shallow_water: 滝の面を間隔ごとに探し、読み戻してまとめる" )
{
    make_heights( 65 );
    terrain::gpu_shallow_water water( *device, 65, 65, 2.0f );
    water.fall_settings().interval = 4;
    const terrain::water_source source{ .x = 10, .z = 10, .flow = 1.0f };
    water.set_sources( std::span( &source, 1 ) );
    // 偽の GPU は段を動かさないので、読み戻しのバッファに面を書いておく(本物なら falls の段が書き、コピーする)
    const auto write_faces = [ & ] {
        for( auto& [ handle, record ] : fake.buffers )
        {
            if( record.name == "ne.shallow_water.fall_readback" )
            {
                const u32 count = 2;
                std::memcpy( record.data.data(), &count, 4 );
                const std::array<shader::shallow_water_fall, 2> faces = { shader::shallow_water_fall{ .sample = 8u | 3u << 16, .direction = 0, .top = 5.0f, .drop = 2.0f },
                                                                          shader::shallow_water_fall{ .sample = 8u | 4u << 16, .direction = 0, .top = 5.0f, .drop = 2.0f } };
                std::memcpy( record.data.data() + 16, faces.data(), sizeof( faces ) );
            }
        }
    };
    frame( water, 0.1f );   // 探して、読み戻すコピーを記録する
    CHECK( fake.has( "dispatch 4 1 1" ) );
    write_faces();
    frame( water, 0.1f );
    CHECK( water.falls().empty() );   // まだ GPU が終えていない(frames_in_flight フレーム後)
    frame( water, 0.1f );
    REQUIRE( water.falls().size() == 1u );
    CHECK( water.falls()[ 0 ].width == 4.0f );
    CHECK( water.falls_version() >= 1u );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( water_fixture, "gpu_shallow_water: 描く側のための値(一番近い水までの距離とその水面)は、水が変わったタイルとその隣だけを間隔ごとに作り直す" )
{
    make_heights( 161 );
    terrain::gpu_shallow_water water( *device, 161, 161, 2.0f, { .sleep = { .sleep_after = 2.0f } } );   // タイル 6 × 6
    water.fall_settings().interval = 0;
    water.set_drawn_water( { .thin_flow = 0.002f, .film_depth = 0.03f, .shore_radius = 4, .interval = 3 } );
    const terrain::water_source source{ .x = 80, .z = 80, .flow = 1.0f };   // タイル 14(2, 2)
    water.set_sources( std::span( &source, 1 ) );

    // 新しく持ったタイル(14 と周り 8 つ)の水面(wet)と近くの水(shore)を作る。持っていない隣のタイルは作らない
    frame( water, 0.5f );
    CHECK( water.tiles().live().size() == 9u );
    CHECK( water.statistics().shore_tiles == 9u );
    CHECK( fake.count( "dispatch 9 1 1" ) == 8 );   // reset + 5 段 + wet + shore
    REQUIRE( fake.last_constant_buffers.contains( "ne.shallow_water_wet.cs" ) );
    REQUIRE( fake.last_constant_buffers.contains( "ne.shallow_water_shore.cs" ) );
    shader::shallow_water_constants constants{};
    std::memcpy( &constants, fake.last_constant_buffers.find( "ne.shallow_water_shore.cs" )->second.data(), sizeof( constants ) );
    CHECK( constants.count == 9u );
    CHECK( constants.thin_flow == 0.002f );
    CHECK( constants.film_depth == 0.03f );
    CHECK( constants.shore_radius == 4u );
    CHECK( read<u32>( "ne.shallow_water.shore_list", 0 ) == 7u );   // タイルの番号の昇順(7、8、9、13、…)

    // 間隔の間は作らず、その間に動いたタイルを次にまとめて作る
    frame( water, 0.5f );
    CHECK( water.statistics().shore_tiles == 0u );
    frame( water, 0.5f );
    CHECK( water.statistics().shore_tiles == 0u );
    frame( water, 0.5f );
    CHECK( water.statistics().shore_tiles == 9u );

    // 眠れば作らない
    for( int i = 0; i < 12 && water.tiles().awake_count() > 0; ++i )
    {
        frame( water, 0.5f );
    }
    REQUIRE( water.tiles().awake_count() == 0u );
    for( int i = 0; i < 4; ++i )
    {
        frame( water, 0.5f );   // 眠る前に動いた分を作り終える
    }
    const int before = dispatches();
    for( int i = 0; i < 4; ++i )
    {
        frame( water, 0.5f );
        CHECK( water.statistics().shore_tiles == 0u );
    }
    CHECK( dispatches() == before );

    // 作り方を変えると、持っているタイル全部を作り直す
    water.set_drawn_water( { .thin_flow = 0.002f, .film_depth = 0.03f, .shore_radius = 2, .interval = 3 } );
    frame( water, 0.5f );
    CHECK( water.statistics().shore_tiles == 9u );
    CHECK( fake.errors.empty() );
}

TEST_CASE_FIXTURE( water_fixture, "gpu_shallow_water: 先回しは 1 フレームに指定のステップまで進め(フレームの時間によらない)、水のタイルの周りを広く持つ。湧く量の倍率を渡す" )
{
    make_heights( 161 );
    terrain::gpu_shallow_water water( *device, 161, 161, 2.0f );   // タイル 6 × 6
    const terrain::water_source source{ .x = 10, .z = 10, .flow = 1.0f };
    water.set_sources( std::span( &source, 1 ) );
    CHECK( water.ring_radius() == 1u );   // 8 ステップ × 3 フレーム × 0.7 サンプル = 17 サンプル(1 タイルより狭い)
    water.warm_up( 30.0f, 32 );
    CHECK( water.ring_radius() == 3u );   // 32 × 3 × 0.7 = 67 サンプル
    CHECK( frame( water, 0.0f ) == 32u );   // 浅いので 1 ステップ 0.5 秒: 32 ステップ = 16 秒
    CHECK( water.tiles().live().size() == 16u );   // タイル 0 の周り 3 つ(4 × 4)
    CHECK( water.warm_up_remaining() == doctest::Approx( 14.0f ) );
    CHECK( frame( water, 0.0f ) == 28u );
    CHECK( water.warm_up_remaining() == 0.0f );
    CHECK( frame( water, 0.0f ) == 0u );    // 終わった: 止めている間は進めない
    CHECK( water.tiles().live().size() == 4u );   // 周り 1 つに戻る

    water.set_source_scale( 2.5f );
    CHECK( frame( water, 0.5f ) == 1u );
    shader::shallow_water_constants constants{};
    std::memcpy( &constants, fake.last_constant_buffers.find( "ne.shallow_water_depth.cs" )->second.data(), sizeof( constants ) );
    CHECK( constants.source_scale == 2.5f );
    CHECK( fake.errors.empty() );
}
