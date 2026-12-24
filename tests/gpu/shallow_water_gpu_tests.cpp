// 浅水方程式の水の GPU 版(terrain::gpu_shallow_water・shallow_water.hlsl)を、CPU 版(terrain::shallow_water)と比べる
// (Windows・D3D12。本物の GPU を使う。GPU を使えなければ飛ばす)。
// 同じ 1 ステップの時間になるよう max_step を短くし(水深から決まる時間より短い)、眠らないようにして、同じ数のステップを進める。
// 大きな水のステップの時間も測る(MESSAGE)

#include "gpu_device.h"

#include "ne/platform/platform.h"
#include "ne/render/render_graph.h"
#include "ne/rhi/device.h"
#include "ne/rhi/unique_handle.h"
#include "ne/terrain/gpu_shallow_water.h"
#include "ne/terrain/height_field.h"
#include "ne/terrain/shallow_water.h"

#include <doctest/doctest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <cmath>
#include <format>
#include <string_view>
#include <vector>

using namespace ne;

namespace
{
    struct gpu_water
    {
        rhi::device& device;
        render::rg_resource_pool pool{ device };
        std::array<rhi::unique_pipeline, 9> pipelines;
        terrain::shallow_water_pipelines handles;
        rhi::unique_buffer heights;

        explicit gpu_water( rhi::device& owner, const terrain::height_field& field ) : device( owner )
        {
            constexpr std::array<std::string_view, 9> names = { "ne.shallow_water_reset.cs", "ne.shallow_water_copy.cs",  "ne.shallow_water_faces.cs", "ne.shallow_water_limit.cs",
                                                                "ne.shallow_water_apply.cs", "ne.shallow_water_depth.cs", "ne.shallow_water_falls.cs",
                                                                "ne.shallow_water_wet.cs",   "ne.shallow_water_shore.cs" };
            for( std::size_t i = 0; i < names.size(); ++i )
            {
                auto code = platform::read_file( platform::executable_directory() / "shaders" / std::format( "{}.cso", names[ i ] ) );
                REQUIRE_MESSAGE( code.has_value(), names[ i ] );
                auto created = rhi::adopt( device, device.create_compute_pipeline( { .compute_shader = code.value(), .debug_name = names[ i ] } ) );
                REQUIRE( created.has_value() );
                pipelines[ i ] = std::move( created ).value();
            }
            handles = { pipelines[ 0 ].get(), pipelines[ 1 ].get(), pipelines[ 2 ].get(), pipelines[ 3 ].get(), pipelines[ 4 ].get(), pipelines[ 5 ].get(),
                        pipelines[ 6 ].get(), pipelines[ 7 ].get(), pipelines[ 8 ].get() };
            std::vector<glm::vec2> samples;
            samples.reserve( std::size_t( field.samples_x() ) * field.samples_z() );
            for( u32 z = 0; z < field.samples_z(); ++z )
            {
                for( u32 x = 0; x < field.samples_x(); ++x )
                {
                    samples.emplace_back( field.sample( x, z ), terrain::no_water );
                }
            }
            auto buffer = rhi::adopt( device, device.create_buffer( { .size = samples.size() * sizeof( glm::vec2 ),
                                                                         .debug_name = "test.heights" },
                                                                    std::as_bytes( std::span( samples ) ) ) );
            REQUIRE( buffer.has_value() );
            heights = std::move( buffer ).value();
        }

        u32 frame( terrain::gpu_shallow_water& water, float seconds )
        {
            rhi::command_context& commands = device.begin_frame();
            render::render_graph graph( device, pool );
            const u32 steps = water.add_passes( graph, graph.import_buffer( "test.heights", heights.get() ), seconds, handles );
            REQUIRE( graph.compile() );
            graph.execute( commands );
            device.end_frame();
            return steps;
        }

        std::vector<float> capture( terrain::gpu_shallow_water& water )
        {
            water.request_capture();
            frame( water, 0.0f );
            device.wait_idle();
            auto depth = water.take_capture( true );
            REQUIRE( depth.has_value() );
            return std::move( depth ).value();
        }
    };

    template <typename Fn>
    terrain::height_field make_field( u32 cells, Fn&& fn )
    {
        terrain::height_field field( { .cells_x = cells, .cells_z = cells, .spacing = 2.0f } );
        field.modify( { 0, 0, field.samples_x(), field.samples_z() }, [ & ]( u32 x, u32 z, float& h ) { h = fn( x, z ); } );
        return field;
    }

    // 同じ時間で進める設定(眠らない)
    terrain::shallow_water_settings same_steps()
    {
        terrain::shallow_water_settings settings;
        settings.max_step = 0.05f;
        settings.sleep.sleep_after = 1e9f;
        return settings;
    }

    struct difference
    {
        float max_depth = 0.0f;   // 水深の差の一番大きな値
        double cpu_volume = 0.0;
        double gpu_volume = 0.0;
    };

    difference compare( const terrain::shallow_water& cpu, const std::vector<float>& gpu, float spacing )
    {
        difference d;
        for( u32 z = 0; z < cpu.samples_z(); ++z )
        {
            for( u32 x = 0; x < cpu.samples_x(); ++x )
            {
                const float g = gpu[ std::size_t( z ) * cpu.samples_x() + x ];
                d.max_depth = std::max( d.max_depth, std::fabs( cpu.depth( x, z ) - g ) );
                d.gpu_volume += double( g ) * spacing * spacing;
            }
        }
        d.cpu_volume = cpu.volume();
        return d;
    }
}

TEST_CASE( "gpu_shallow_water: ダムの決壊は CPU 版と同じ水深になる(体積も保つ)" * doctest::test_suite( test::gpu_suite ) )
{
    rhi::device* device = test::gpu();
    REQUIRE( device != nullptr );
    // 平らな 96 セル(タイル 4 × 4)、西の 20 列に 2 m の水。壁で閉じる
    terrain::height_field field = make_field( 96, []( u32, u32 ) { return 0.0f; } );
    field.modify_water( { 0, 0, field.samples_x(), field.samples_z() }, []( u32 x, u32, float& w ) { w = x < 20 ? 2.0f : terrain::no_water; } );
    terrain::shallow_water_settings settings = same_steps();
    settings.open_edges = false;
    terrain::shallow_water cpu( field, settings );
    cpu.fill_from( field );
    gpu_water runner( *device, field );
    terrain::gpu_shallow_water gpu( *device, field.samples_x(), field.samples_z(), field.spacing(), settings );
    gpu.fill_from( field );
    for( int i = 0; i < 400; ++i )   // 20 秒
    {
        CHECK( runner.frame( gpu, 0.05f ) == 1u );
        CHECK( cpu.advance( field, 0.05f ) == 1u );
    }
    const difference d = compare( cpu, runner.capture( gpu ), field.spacing() );
    MESSAGE( std::format( "水深の差の最大 {:.2e} m、体積 CPU {:.3f} GPU {:.3f} m³", d.max_depth, d.cpu_volume, d.gpu_volume ) );
    CHECK( d.max_depth < 1e-3f );
    CHECK( d.gpu_volume == doctest::Approx( d.cpu_volume ).epsilon( 1e-4 ) );

}

TEST_CASE( "gpu_shallow_water: 坂を流れる湧き水と海は CPU 版と同じ水深・流れ出る量になる" * doctest::test_suite( test::gpu_suite ) )
{
    rhi::device* device = test::gpu();
    REQUIRE( device != nullptr );
    // 南へ 2% で下る坂(縁から外へ流れ出る)。東の 10 列は海(水面 0 m、地面 −1 m)
    terrain::height_field field = make_field( 128, []( u32 x, u32 z ) { return x >= 119 ? -1.0f : 20.0f - 0.04f * float( z ); } );
    std::vector<u8> sea( std::size_t( field.samples_x() ) * field.samples_z(), 0 );
    for( u32 z = 0; z < field.samples_z(); ++z )
    {
        for( u32 x = 119; x < field.samples_x(); ++x )
        {
            sea[ std::size_t( z ) * field.samples_x() + x ] = 1;
        }
    }
    const std::array<terrain::water_source, 2> sources = { terrain::water_source{ .x = 40, .z = 4, .flow = 2.0f },
                                                           terrain::water_source{ .x = 100, .z = 10, .flow = 1.0f } };
    const terrain::shallow_water_settings settings = same_steps();
    terrain::shallow_water cpu( field, settings );
    cpu.set_fixed( sea, 0.0f );
    cpu.set_sources( sources );
    gpu_water runner( *device, field );
    terrain::gpu_shallow_water gpu( *device, field.samples_x(), field.samples_z(), field.spacing(), settings );
    gpu.set_fixed( sea, 0.0f );
    gpu.set_sources( sources );
    for( int i = 0; i < 1200; ++i )   // 60 秒
    {
        runner.frame( gpu, 0.05f );
        cpu.advance( field, 0.05f );
    }
    const difference d = compare( cpu, runner.capture( gpu ), field.spacing() );
    MESSAGE( std::format( "水深の差の最大 {:.2e} m、体積 CPU {:.3f} GPU {:.3f} m³、流れ出た水 CPU {:.2f} GPU {:.2f} m³", d.max_depth, d.cpu_volume, d.gpu_volume,
                          cpu.outflow(), gpu.outflow() ) );
    CHECK( d.max_depth < 2e-3f );
    CHECK( d.gpu_volume == doctest::Approx( d.cpu_volume ).epsilon( 1e-3 ) );
    CHECK( gpu.outflow() == doctest::Approx( cpu.outflow() ).epsilon( 0.05 ) );   // GPU は読み戻した速さ × 時間
}

TEST_CASE( "gpu_shallow_water: 縁の外の湖・川との出入りは CPU 版と同じ" * doctest::test_suite( test::gpu_suite ) )
{
    rhi::device* device = test::gpu();
    REQUIRE( device != nullptr );
    // 平らな地面に水面 3 m。北の縁の外は 2 m の湖と川(西の半分は外の水が無い)、ほかの縁は 3 m の川
    terrain::height_field field = make_field( 64, []( u32, u32 ) { return 0.0f; } );
    field.modify_water( { 0, 0, field.samples_x(), field.samples_z() }, []( u32, u32, float& w ) { w = 3.0f; } );
    const u32 n = field.samples_x();
    std::vector<terrain::water_edge> edges( 4 * std::size_t( n ), { .level = 3.0f, .standing = false } );
    for( u32 x = 0; x < n; ++x )
    {
        edges[ x ] = x < n / 2 ? terrain::water_edge{} : terrain::water_edge{ .level = 2.0f, .standing = x % 2 == 0 };
    }
    const terrain::shallow_water_settings settings = same_steps();
    terrain::shallow_water cpu( field, settings );
    cpu.fill_from( field );
    cpu.set_edges( edges, 16.0f );
    gpu_water runner( *device, field );
    terrain::gpu_shallow_water gpu( *device, field.samples_x(), field.samples_z(), field.spacing(), settings );
    gpu.fill_from( field );
    gpu.set_edges( edges, 16.0f );
    for( int i = 0; i < 400; ++i )   // 20 秒
    {
        runner.frame( gpu, 0.05f );
        cpu.advance( field, 0.05f );
    }
    const difference d = compare( cpu, runner.capture( gpu ), field.spacing() );
    MESSAGE( std::format( "水深の差の最大 {:.2e} m、体積 CPU {:.3f} GPU {:.3f} m³、流れ出た水 CPU {:.2f} GPU {:.2f} m³", d.max_depth, d.cpu_volume, d.gpu_volume,
                          cpu.outflow(), gpu.outflow() ) );
    CHECK( d.max_depth < 2e-3f );
    CHECK( d.gpu_volume == doctest::Approx( d.cpu_volume ).epsilon( 1e-3 ) );
    CHECK( gpu.outflow() == doctest::Approx( cpu.outflow() ).epsilon( 0.05 ) );
}

TEST_CASE( "gpu_shallow_water: 崖を流れ落ちる水から滝を見つける" * doctest::test_suite( test::gpu_suite ) )
{
    rhi::device* device = test::gpu();
    REQUIRE( device != nullptr );
    // 南へ 1% で下る台地(z < 40)から 8 m の崖、その下も 1% で下る。湧き水は、水が 60 秒のうちに崖から十分に落ちるように、崖の 20 m 手前に置く
    terrain::height_field field = make_field( 96, []( u32, u32 z ) { return ( z < 40 ? 10.0f : 2.0f ) - 0.02f * float( z ); } );
    gpu_water runner( *device, field );
    terrain::gpu_shallow_water gpu( *device, field.samples_x(), field.samples_z(), field.spacing(), same_steps() );
    gpu.fall_settings().interval = 10;
    const terrain::water_source source{ .x = 48, .z = 30, .flow = 3.0f };
    gpu.set_sources( std::span( &source, 1 ) );
    for( int i = 0; i < 1200; ++i )   // 60 秒
    {
        runner.frame( gpu, 0.05f );
    }
    device->wait_idle();
    for( int i = 0; i < 12; ++i )   // 読み戻しを受け取る
    {
        runner.frame( gpu, 0.0f );
    }
    REQUIRE_FALSE( gpu.falls().empty() );
    if( gpu.falls().empty() )
    {
        return;   // 例外を使わないので、REQUIRE が失敗しても続きが動く
    }
    const terrain::waterfall& fall = *std::ranges::max_element( gpu.falls(), {}, []( const terrain::waterfall& f ) { return f.width; } );
    MESSAGE( std::format( "滝 {} 個、最初: 幅 {:.1f} m 落差 {:.2f} m 位置 ({:.1f}, {:.2f}, {:.1f}) 向き ({}, {})", gpu.falls().size(), fall.width, fall.height,
                          fall.top.x, fall.top.y, fall.top.z, fall.direction.x, fall.direction.y ) );
    CHECK( fall.direction == glm::vec2( 0.0f, 1.0f ) );
    CHECK( fall.top.z == doctest::Approx( 39.5f * 2.0f ) );
    CHECK( fall.height > 6.0f );
}

TEST_CASE( "gpu_shallow_water: 1024 × 1024 サンプル(タイル 1024 個)の水の 1 ステップの時間" * doctest::test_suite( test::gpu_suite ) )
{
    rhi::device* device = test::gpu();
    REQUIRE( device != nullptr );
    // ゆるい起伏に水面 3 m(全部のタイルに水。眠らない)
    terrain::height_field field = make_field( 1023, []( u32 x, u32 z ) { return 1.0f + std::sin( float( x ) * 0.05f ) * std::cos( float( z ) * 0.04f ); } );
    field.modify_water( { 0, 0, field.samples_x(), field.samples_z() }, []( u32, u32, float& w ) { w = 3.0f; } );
    terrain::shallow_water_settings settings = same_steps();
    settings.open_edges = false;
    gpu_water runner( *device, field );
    terrain::gpu_shallow_water gpu( *device, field.samples_x(), field.samples_z(), field.spacing(), settings );
    gpu.fill_from( field );
    runner.frame( gpu, 0.05f );
    device->wait_idle();
    constexpr u32 frames = 20;
    const auto start = std::chrono::steady_clock::now();
    u32 steps = 0;
    for( u32 i = 0; i < frames; ++i )
    {
        steps += runner.frame( gpu, 0.4f );   // 8 ステップ
    }
    device->wait_idle();
    const double ms = std::chrono::duration<double, std::milli>( std::chrono::steady_clock::now() - start ).count();
    MESSAGE( std::format( "タイル {}、{} ステップで {:.1f} ms(1 ステップ {:.3f} ms、セルあたり {:.2f} ns)", gpu.statistics().tiles, steps, ms, ms / steps,
                          ms * 1e6 / ( double( steps ) * gpu.statistics().tiles * 1024.0 ) ) );
    CHECK( steps == frames * terrain::gpu_shallow_water::max_steps_per_frame );
}
