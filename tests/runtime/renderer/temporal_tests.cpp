// 前のフレームを使う機能: ne.taa、ne.motion_blur

#include "renderer_fixture.h"

#include <algorithm>
#include <cmath>
#include <mutex>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

TEST_CASE_FIXTURE( renderer_fixture, "ne.taa はフレームごとに違うジッターを入れ、前のフレームのカメラにもそのジッターが残る" )
{
    const auto pipeline = create_pipeline( default_pipeline );
    REQUIRE( pipeline->set_parameter( "taa", "jitter_phases", "4" ) );
    std::vector<render_view> views;
    pipeline->set( render_phase::after_lighting, "recorder", std::make_unique<view_recorder>( views, fake ) );
    for( int frame = 0; frame < 5; ++frame )
    {
        render( *pipeline );
    }
    REQUIRE( views.size() == 5 );
    CHECK( views[ 0 ].camera.jitter != views[ 1 ].camera.jitter );
    CHECK( views[ 4 ].camera.jitter == views[ 0 ].camera.jitter );   // 4 フレームで1周
    CHECK( views[ 1 ].previous_camera.jitter == views[ 0 ].camera.jitter );
    for( const render_view& view : views )
    {
        CHECK( view.temporal_accumulation );   // GTAO などがノイズをフレームごとに変える
        CHECK( std::abs( view.camera.jitter.x ) <= 0.5f );
        CHECK( std::abs( view.camera.jitter.y ) <= 0.5f );
        CHECK( view.camera.unjittered_view_projection == views[ 0 ].camera.unjittered_view_projection );
    }
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.taa は2枚の履歴を交互に使い、フレームをまたいだ状態が合う" )
{
    const auto pipeline = create_pipeline( default_pipeline );
    for( int frame = 0; frame < 4; ++frame )
    {
        render( *pipeline );   // 偽 rhi が状態の食い違いを errors に記録する(render() が空であることを確認する)
        CHECK( fake.count( "dispatch" ) > 0 );
    }
    std::scoped_lock lock( fake.mutex );
    CHECK( std::ranges::count_if( fake.textures, []( const auto& t ) { return t.second.name.starts_with( "rg.taa.history" ); } ) == 2 );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.motion_blur はタイル・近傍・ぼかしの 3 パスで scene_color を置き換え、前のフレームが無ければ何もしない" )
{
    const auto plain = create_pipeline( default_pipeline );
    render( *plain );
    render( *plain, glm::vec3( 1, 5, 10 ) );
    const u32 plain_passes = frame_renderer.statistics().passes;
    const int plain_tiles = fake.count( "dispatch 10 6 1" );   // ブルームの縮小にも同じ数の dispatch がある

    const auto pipeline = create_pipeline( default_pipeline );
    REQUIRE( pipeline->add( render_phase::post_process, "motion_blur", "ne.motion_blur" ) );
    frame_renderer.reset_history();
    render( *pipeline );
    CHECK( frame_renderer.statistics().passes == plain_passes );   // reset_history() の後のフレーム: 前の位置が無い
    render( *pipeline, glm::vec3( 1, 5, 10 ) );                     // カメラを動かす
    INFO( fake.dump() );
    CHECK( frame_renderer.statistics().passes == plain_passes + 3 );
    CHECK( fake.count( "dispatch 10 6 1" ) == plain_tiles + 1 );   // 320x180 を 32 ピクセルのタイルで(タイルのパスは 1 グループ 1 タイル)
    CHECK( fake.count( "dispatch 2 1 1" ) >= 1 );    // 近傍: 10x6 のタイルを 8x8 で
    CHECK( fake.count( "dispatch 40 23 1" ) >= 1 );  // ぼかす: 320x180 を 8x8 で

    REQUIRE( pipeline->set_parameter( "motion_blur", "shutter", "0" ) );
    render( *pipeline );
    CHECK( frame_renderer.statistics().passes == plain_passes );   // シャッター 0 なら何もしない
}
