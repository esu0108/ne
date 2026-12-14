// ne.environment_capture: 頼み(environment_capture_request)のあるビューだけ、scene_color を読み戻して数フレーム後に出す

#include "renderer_fixture.h"

#include "interop/environment_capture.h"

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

TEST_CASE_FIXTURE( renderer_fixture, "ne.environment_capture: 頼みのあるビューの scene_color を、frames_in_flight フレーム後に publish_frame() で出す。待つ間は waiting()" )
{
    const auto pipeline = create_pipeline( default_pipeline );
    REQUIRE( pipeline->add( render_phase::transparent, "capture", "ne.environment_capture" ) );

    render( *pipeline );   // 頼みが無ければ何もしない
    CHECK_FALSE( fake.last_constants.contains( "ne.environment_capture.cs" ) );

    capture = environment_capture_request{ .request = 5, .face = 3 };
    render( *pipeline );
    REQUIRE( fake.last_constants.contains( "ne.environment_capture.cs" ) );
    const std::vector<u32>& constants = fake.last_constants.at( "ne.environment_capture.cs" );   // shader::environment_capture_constants
    REQUIRE( constants.size() == 4 );
    CHECK( constants[ 1 ] == 320 );   // scene_color の大きさ
    CHECK( constants[ 2 ] == 180 );
    CHECK( captured.empty() );        // 読み戻しは数フレーム後
    CHECK( pipeline->waiting() );     // 描くものが無くてもフレームを回してもらう

    capture.reset();
    for( u32 i = 0; i < rhi::frames_in_flight; ++i )
    {
        render( *pipeline );
    }
    REQUIRE( captured.size() == 1 );
    CHECK( captured[ 0 ].request == 5 );
    CHECK( captured[ 0 ].face == 3 );
    CHECK( captured[ 0 ].width == 320 );
    CHECK( captured[ 0 ].height == 180 );
    CHECK( captured[ 0 ].radiance.size() == 320u * 180u );

    CHECK_FALSE( pipeline->waiting() );
    render( *pipeline );
    CHECK( captured.size() == 1 );   // 1 度だけ
}
