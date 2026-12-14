// 被写界深度: ne.depth_of_field と ne.debug.circle_of_confusion(ぼけの大きさはカメラのレンズ camera_lens で決まる)

#include "renderer_fixture.h"

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

TEST_CASE_FIXTURE( renderer_fixture, "ne.depth_of_field は半解像度の 4 パスと全解像度の重ねるパスで scene_color を置き換え、ぼけないレンズでは何もしない" )
{
    const auto plain = create_pipeline( default_pipeline );
    render( *plain );
    render( *plain );   // 最初のフレームだけのパス(履歴の初期化など)を数えない
    const u32 plain_passes = frame_renderer.statistics().passes;
    const int plain_setup = fake.count( "dispatch 10 6 1" );   // ブルームの縮小にも同じ数の dispatch がある
    const int plain_half = fake.count( "dispatch 20 12 1" );
    const int plain_full = fake.count( "dispatch 40 23 1" );

    const auto pipeline = create_pipeline( default_pipeline );
    REQUIRE( pipeline->add( render_phase::post_process, "dof", "ne.depth_of_field" ) );
    render( *pipeline );
    render( *pipeline );
    CHECK( frame_renderer.statistics().passes == plain_passes );   // レンズが無い

    lens = camera_lens{ .focus_distance = 10.0f, .f_stop = 2.8f };   // 近い面(0.1 m)の近くの物が手前にぼける
    render( *pipeline );
    INFO( fake.dump() );
    CHECK( frame_renderer.statistics().passes == plain_passes + 5 );
    CHECK( fake.count( "dispatch 10 6 1" ) == plain_setup + 1 );   // 準備: 160x90 を 16x16 のタイルで(1 グループ 1 タイル)
    CHECK( fake.count( "dispatch 2 1 1" ) >= 1 );                   // 近傍: 10x6 のタイルを 8x8 で
    CHECK( fake.count( "dispatch 20 12 1" ) == plain_half + 2 );    // 集める・最終処理: 160x90 を 8x8 で
    CHECK( fake.count( "dispatch 40 23 1" ) == plain_full + 1 );    // 重ねる: 320x180 を 8x8 で

    lens->f_stop = 0.0f;   // ピンホール
    render( *pipeline );
    CHECK( frame_renderer.statistics().passes == plain_passes );

    lens = camera_lens{ .focus_distance = 0.5f, .f_stop = 64.0f };   // 絞ると、どこも 1 ピクセルに届かない
    render( *pipeline );
    CHECK( frame_renderer.statistics().passes == plain_passes );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.debug.circle_of_confusion はレンズがあれば 1 パスで描き、ぼけが小さくても描く" )
{
    const auto plain = create_pipeline( default_pipeline );
    render( *plain );
    render( *plain );
    const u32 plain_passes = frame_renderer.statistics().passes;

    const auto pipeline = create_pipeline( default_pipeline );
    REQUIRE( pipeline->add( render_phase::post_process, "coc", "ne.debug.circle_of_confusion" ) );
    render( *pipeline );
    render( *pipeline );
    CHECK( frame_renderer.statistics().passes == plain_passes );   // レンズが無い

    lens = camera_lens{ .focus_distance = 0.5f, .f_stop = 64.0f };
    render( *pipeline );
    CHECK( frame_renderer.statistics().passes == plain_passes + 1 );
}
