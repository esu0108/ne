// ne.lightmaps のベイクの進み(render::lightmaps::bake_job): ページごとに ラスター → トレース(見本を分ける)→ 最終処理 → 読み戻しを待つ

#include "render/lightmaps/bake_job.h"

#include <doctest/doctest.h>

using namespace ne;
using stage = render::lightmaps::bake_job::stage;

TEST_CASE( "bake_job: ページごとに raster → trace(見本を samples_per_frame ずつ)→ finish → wait_readback。読み戻したら次のページ" )
{
    render::lightmaps::bake_job bake( 2, 5, 2 );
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

    CHECK( render::lightmaps::bake_job( 0, 4, 4 ).done() );   // ページが無い
}
