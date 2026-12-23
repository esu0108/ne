// ne.lightmaps のベイクの進み(render::lightmaps::bake_job): ページごとに ラスター → トレース(見本を分ける)→ 最終処理 → 読み戻しを待つ。
// 続けてプローブのまとまりごとに 位置を送る → トレース → 読み戻しのコピー → 読み戻しを待つ

#include "render/lightmaps/bake_job.h"

#include <doctest/doctest.h>

using namespace ne;
using stage = render::lightmaps::bake_job::stage;

TEST_CASE( "bake_job: ページごとに raster → trace(見本を samples_per_frame ずつ)→ finish → wait_readback。読み戻したら次のページ" )
{
    render::lightmaps::bake_job bake( { .pages = 2, .samples = 5, .samples_per_frame = 2 } );
    CHECK( bake.progress() == 0.0f );
    CHECK( bake.next().kind == stage::raster );
    bake.advance();
    u32 traced = 0;
    for( const u32 expected : { 2u, 2u, 1u } )
    {
        const auto step = bake.next();
        REQUIRE( step.kind == stage::trace );
        CHECK( step.first_sample == traced );
        CHECK( step.samples == expected );
        traced += step.samples;
        bake.advance();
    }
    CHECK( bake.next().kind == stage::finish );
    CHECK( bake.progress() == doctest::Approx( 0.5f ) );
    bake.advance();
    CHECK( bake.next().kind == stage::wait_readback );
    bake.advance();   // 待っている間は変わらない
    CHECK( bake.next().kind == stage::wait_readback );
    bake.page_read();
    CHECK( bake.page() == 1 );
    CHECK( bake.next().kind == stage::raster );
    CHECK( bake.next().page == 1 );
    CHECK( bake.progress() == doctest::Approx( 0.5f ) );

    bake.page_read();   // 読み戻しを待っていなければ何もしない
    CHECK( bake.page() == 1 );
    bake.advance();
    for( int i = 0; i < 3; ++i )
    {
        bake.advance();
    }
    bake.advance();
    bake.page_read();
    CHECK( bake.done() );
    CHECK( bake.next().kind == stage::done );
    CHECK( bake.progress() == 1.0f );

    CHECK( render::lightmaps::bake_job( { .pages = 0, .samples = 4, .samples_per_frame = 4 } ).done() );   // ページもプローブも無い
}

TEST_CASE( "bake_job: ページの後にプローブのまとまりを upload → trace(プローブの見本の数で)→ finish → wait_readback。進み具合は両方で数える" )
{
    render::lightmaps::bake_job bake( { .pages = 1, .samples = 2, .samples_per_frame = 2, .probe_batches = 2, .probe_samples = 6, .probe_samples_per_frame = 4 } );
    CHECK_FALSE( bake.probes() );
    for( int i = 0; i < 3; ++i )   // raster、trace、finish
    {
        bake.advance();
    }
    bake.page_read();
    CHECK( bake.probes() );
    CHECK( bake.batch() == 0 );
    CHECK( bake.page() == 1 );   // ページはもう無い
    CHECK( bake.progress() == doctest::Approx( 1.0f / 3.0f ) );
    auto step = bake.next();
    CHECK( step.kind == stage::upload );
    CHECK( step.probes );
    CHECK( step.page == 0 );
    bake.advance();
    step = bake.next();
    REQUIRE( step.kind == stage::trace );
    CHECK( step.samples == 4 );
    bake.advance();
    step = bake.next();
    CHECK( step.first_sample == 4 );
    CHECK( step.samples == 2 );
    bake.advance();
    CHECK( bake.next().kind == stage::finish );
    bake.advance();
    bake.page_read();
    CHECK( bake.batch() == 1 );
    CHECK( bake.next().page == 1 );
    for( int i = 0; i < 4; ++i )   // upload、trace × 2、finish
    {
        bake.advance();
    }
    bake.page_read();
    CHECK( bake.done() );

    render::lightmaps::bake_job probes_only( { .probe_batches = 1 } );   // ページが無くてもプローブだけベイクする
    CHECK( probes_only.next().kind == stage::upload );
}
