#include "ne/job/job.h"
#include "ne/terrain/height_field.h"
#include "ne/terrain/shallow_water.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

using namespace ne;

namespace
{
    // 一辺 cells セル(2 m)。高さは fn( x, z )(サンプルの番号)
    template <typename Fn>
    terrain::height_field make_field( u32 cells, Fn&& fn )
    {
        terrain::height_field field( { .cells_x = cells, .cells_z = cells, .spacing = 2.0f } );
        field.modify( { 0, 0, field.samples_x(), field.samples_z() }, [ & ]( u32 x, u32 z, float& h ) { h = fn( x, z ); } );
        return field;
    }
}

TEST_CASE( "terrain::shallow_water: 窪地の静かな水は動かない(流れも体積も変わらない)" )
{
    // すり鉢(真ん中が 0 m、縁へ上がる)に水面 3 m まで水
    terrain::height_field field = make_field( 64, []( u32 x, u32 z ) {
        const float dx = float( x ) - 32.0f, dz = float( z ) - 32.0f;
        return 0.004f * ( dx * dx + dz * dz );
    } );
    field.modify_water( { 0, 0, field.samples_x(), field.samples_z() }, []( u32, u32, float& w ) { w = 3.0f; } );
    terrain::shallow_water water( field, { .open_edges = false } );
    water.fill_from( field );
    const double before = water.volume();
    REQUIRE( before > 0.0 );
    water.advance( field, 60.0f );
    CHECK( water.volume() == doctest::Approx( before ).epsilon( 1e-5 ) );
    CHECK( water.awake_tiles() == 0u );   // 動かない水のタイルは眠る
    CHECK( std::fabs( water.flow( 32, 32 ).x ) < 1e-4f );
    CHECK( water.depth( 32, 32 ) == doctest::Approx( 3.0f ).epsilon( 1e-4 ) );
}

TEST_CASE( "terrain::shallow_water: 平らな所で水の柱が崩れても、体積は変わらず水深は負にならない(壁で囲む)" )
{
    terrain::height_field field = make_field( 96, []( u32, u32 ) { return 0.0f; } );
    field.modify_water( { 40, 40, 56, 56 }, []( u32, u32, float& w ) { w = 4.0f; } );
    terrain::shallow_water water( field, { .open_edges = false } );
    water.fill_from( field );
    const double before = water.volume();
    std::unique_ptr<job::scheduler> jobs = job::scheduler::create( { .worker_threads = 3 } ).value();
    water.advance( field, 30.0f, jobs.get() );
    CHECK( water.volume() == doctest::Approx( before ).epsilon( 1e-4 ) );
    bool negative = false;
    u32 wet = 0;
    u32 far = 0;   // 水の柱のあったタイル(x 32〜63)より東の水のあるサンプル
    for( u32 z = 0; z < field.samples_z(); ++z )
    {
        for( u32 x = 0; x < field.samples_x(); ++x )
        {
            negative = negative || water.depth( x, z ) < 0.0f;
            wet += water.depth( x, z ) > 1e-3f ? 1u : 0u;
            far += x >= 64 && water.depth( x, z ) > 1e-3f ? 1u : 0u;
        }
    }
    CHECK_FALSE( negative );
    CHECK( water.depth( 48, 48 ) < 4.0f );   // 崩れた
    CHECK( wet > 4u * 16u * 16u );           // 広がった
    CHECK( far > 0u );                       // 隣のタイルの先へも
}

TEST_CASE( "terrain::shallow_water: 坂に湧かせた水は下って縁から流れ出し、出る量が湧く量に近づく。せき止めると水がたまる" )
{
    // x の向きに 2% 下る坂(真ん中に溝)
    const auto ground = []( u32 x, u32 z ) { return 10.0f - 0.04f * float( x ) + 0.05f * std::fabs( float( z ) - 32.0f ); };
    terrain::height_field field = make_field( 64, ground );
    terrain::shallow_water water( field );
    const terrain::water_source source{ .x = 4, .z = 32, .flow = 2.0f };
    water.set_sources( std::span( &source, 1 ) );
    water.advance( field, 600.0f );
    const double out_before = water.outflow();
    water.advance( field, 120.0f );
    CHECK( ( water.outflow() - out_before ) / 120.0 == doctest::Approx( 2.0 ).epsilon( 0.1 ) );
    CHECK( water.depth( 30, 32 ) > 0.01f );
    CHECK( water.flow( 30, 32 ).x > 0.0f );   // 下流へ

    // 流れが落ち着くと、タイルは眠る(計算しない)
    water.advance( field, 120.0f );
    CHECK( water.awake_tiles() < water.tiles() );

    // 下流を 3 m の土手でせき止めると(変えた所を起こす)、上流に水がたまって深くなる
    const float before = water.depth( 30, 32 );
    field.modify( { 40, 0, 42, field.samples_z() }, [ & ]( u32 x, u32 z, float& h ) { h = ground( x, z ) + 3.0f; } );
    water.wake( { 40, 0, 42, field.samples_z() } );
    water.advance( field, 300.0f );
    CHECK( water.depth( 30, 32 ) > before + 0.3f );
}

TEST_CASE( "terrain::shallow_water: 縁の外が湖なら水面がそろう所まで出入りし、川なら出るだけ。外に水が無ければ地面まで流れ出る" )
{
    // 平らな地面(0 m)に水面 3 m の湖。北の縁(z = 0)の外の水を変える。ほかの縁の外は水面 3 m の川(湖より低くならないので出入りしない。壁の代わり)
    terrain::height_field field = make_field( 64, []( u32, u32 ) { return 0.0f; } );
    field.modify_water( { 0, 0, field.samples_x(), field.samples_z() }, []( u32, u32, float& w ) { w = 3.0f; } );
    const u32 n = field.samples_x();
    const auto edges = [ & ]( terrain::water_edge north ) {
        std::vector<terrain::water_edge> e( 4 * std::size_t( n ), { .level = 3.0f, .standing = false } );
        std::fill_n( e.begin(), n, north );   // 北の縁が先
        return e;
    };
    const auto run = [ & ]( std::span<const terrain::water_edge> e ) {   // 600 秒
        terrain::shallow_water water( field );
        water.fill_from( field );
        water.set_edges( e, 16.0f );
        water.advance( field, 600.0f );
        return water;
    };
    const double one_metre = double( n ) * double( n ) * 4.0;   // 湖の水面 1 m 分の体積(m³)

    // 外も同じ水面: 動かない
    const terrain::shallow_water same = run( edges( { .level = 3.0f, .standing = true } ) );
    CHECK( std::fabs( same.outflow() ) < 1.0 );
    CHECK( same.depth( 32, 32 ) == doctest::Approx( 3.0f ).epsilon( 1e-3 ) );

    // 外の湖が 1 m 低い: 縁は外の水面(2 m)にそろい、湖は揺れながら(静振)外の水面のまわりに落ち着く。下がり過ぎた分は外から戻る
    {
        terrain::shallow_water lake( field );
        lake.fill_from( field );
        const std::vector<terrain::water_edge> e = edges( { .level = 2.0f, .standing = true } );
        lake.set_edges( e, 16.0f );
        lake.advance( field, 360.0f );
        double mean = 0.0;   // 揺れの周期(約 2 分)の 2 つ分の平均の水深
        float lowest = 3.0f;
        for( int i = 0; i < 24; ++i )
        {
            lake.advance( field, 10.0f );
            mean += lake.volume() / one_metre / 24.0;
            lowest = std::min( { lowest, lake.depth( 0, 0 ), lake.depth( 32, 0 ), lake.depth( n - 1, 0 ) } );
        }
        CHECK( mean == doctest::Approx( 2.0 ).epsilon( 0.03 ) );
        CHECK( lowest > 1.99f );   // 縁は外の水面より下がらない
    }

    // 外の川が 1 m 低い: 流れ出るが、外から入らないので、揺れて外より低くなった分は戻らない(湖より多く出る)
    const terrain::shallow_water river = run( edges( { .level = 2.0f, .standing = false } ) );
    CHECK( river.outflow() > 1.1 * one_metre );
    CHECK( river.volume() < 1.9 * one_metre );

    // 外に水が無い・外の水を渡さない: 地面の高さまで流れ出る
    CHECK( run( edges( {} ) ).depth( 32, 32 ) < 1.0f );
    CHECK( run( {} ).depth( 32, 32 ) < 1.0f );
}

TEST_CASE( "terrain::shallow_water: 海は水面を保ち、水の無いタイルは手放す。水面を field に書く" )
{
    // x < 20 は海面(0 m)より低い
    terrain::height_field field = make_field( 128, []( u32 x, u32 ) { return float( x ) * 0.1f - 2.0f; } );
    std::vector<u8> sea( std::size_t( field.samples_x() ) * field.samples_z(), 0 );
    for( u32 z = 0; z < field.samples_z(); ++z )
    {
        for( u32 x = 0; x < 20; ++x )
        {
            sea[ std::size_t( z ) * field.samples_x() + x ] = 1;
        }
    }
    terrain::shallow_water water( field, { .open_edges = false } );
    water.set_fixed( std::move( sea ), 0.0f );
    field.modify_water( { 0, 0, 20, field.samples_z() }, []( u32, u32, float& w ) { w = 0.0f; } );
    water.fill_from( field );
    water.advance( field, 20.0f );
    CHECK( water.depth( 5, 10 ) == 0.0f );    // 海は持たない(水面は fixed_level)
    CHECK( water.depth( 100, 10 ) == 0.0f );
    CHECK( water.tiles() == 0u );             // 水の無い陸と、全部が海のタイルは持たない

    // 陸に湧かせた水は海へ流れ込み、海との間の面を通って消える(海は水面を保つ)
    const terrain::water_source source{ .x = 60, .z = 64, .flow = 1.0f };
    water.set_sources( std::span( &source, 1 ) );
    water.advance( field, 600.0f );
    CHECK( water.depth( 30, 64 ) > 0.0f );    // 坂を下って海の近くまで
    CHECK( water.volume() < 600.0 );          // ほとんどは海へ

    terrain::height_field written = make_field( 128, []( u32 x, u32 ) { return float( x ) * 0.1f - 2.0f; } );
    water.write_water( written );
    CHECK( written.wet( 5, 10 ) );
    CHECK( written.water_sample( 5, 10 ) == doctest::Approx( 0.0f ).epsilon( 1e-3 ) );
    CHECK_FALSE( written.wet( 100, 10 ) );
}

TEST_CASE( "terrain::shallow_water: 急な坂の流れも、速さをフルード数 max_froude までに抑えて落ち着き、眠る" )
{
    // x の向きに 20% 下る坂の溝
    terrain::height_field field = make_field( 64, []( u32 x, u32 z ) { return 40.0f - 0.4f * float( x ) + 0.3f * std::fabs( float( z ) - 32.0f ); } );
    terrain::shallow_water water( field );
    const terrain::water_source source{ .x = 4, .z = 32, .flow = 3.0f };
    water.set_sources( std::span( &source, 1 ) );
    water.advance( field, 300.0f );
    CHECK( water.awake_tiles() == 0u );
    // 速さは √(g h) まで
    const float h = water.depth( 30, 32 );
    REQUIRE( h > 0.01f );
    CHECK( water.flow( 30, 32 ).x <= h * std::sqrt( 9.81f * h ) * 1.01f );
}
