// render::light_probe_planner の全体のベイク(full_bake()): 同時に置くボリューム、組に分けるボリューム、失敗

#include "light_probe_support.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/packing.hpp>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;
using namespace ne::render::light_probe_test;

TEST_CASE( "ライトプローブ: 全体のベイクは、スロットに入るボリュームなら全部を同時に置き、全部が終わってから全部を返す" )
{
    // 32 × 1 × 1 = ブリック 8 個。カメラの近くはブリック 0 だけ
    light_probe_settings settings = small_settings;
    settings.max_probes = 16 * 64;   // 全体のベイクに 12 スロット
    settings.stream_distance = 2.0f;
    const std::vector<light_probe_volume> volumes = { { .key = 5, .size = glm::vec3( 32.0f, 1.0f, 1.0f ) } };
    const glm::vec3 camera( -16.0f, 0.0f, 0.0f );
    light_probe_planner planner;
    planner.plan( volumes, at( {}, false, noon, nullptr, camera ), settings );
    CHECK( planner.resident( 5 ).size() <= 1 );
    CHECK_FALSE( planner.full_bake().status() );

    planner.full_bake().start( 3, 5 );
    int frames = 0;
    std::vector<light_probe_bake_brick> reported;
    while( frames++ < 200 )
    {
        planner.plan( volumes, at( {}, false, noon, nullptr, camera ), settings );
        reported.insert( reported.end(), planner.full_bake().bricks().begin(), planner.full_bake().bricks().end() );
        REQUIRE( planner.full_bake().status() );
        if( planner.full_bake().status()->finished )
        {
            break;
        }
        CHECK( planner.resident( 5 ).size() <= 8 );
        CHECK( reported.empty() );   // 全部が終わるまで返さない
    }
    REQUIRE( planner.full_bake().status()->finished );
    CHECK_FALSE( planner.full_bake().status()->failed );
    CHECK( planner.full_bake().status()->total == 8 );
    CHECK( planner.full_bake().status()->done == 8 );
    REQUIRE( reported.size() == 8 );
    CHECK( std::ranges::all_of( reported, &light_probe_bake_brick::final ) );
    CHECK( frames == 31 );   // 32 個 × 4 回 = 128 回のうち、始める前のフレームに 4 回。残り 124 回 ÷ 4 個
    // 次のフレームで終わり、遠いブリックは外す
    planner.plan( volumes, at( {}, false, noon, nullptr, camera ), settings );
    CHECK_FALSE( planner.full_bake().status() );
    CHECK( planner.resident( 5 ).size() == 1 );
}

TEST_CASE( "ライトプローブ: 全体のベイクは、入らないボリュームを組に分け、1 巡目の値を返してもらってから 2 巡目で残りの bounces をベイクする" )
{
    light_probe_settings settings = small_settings;
    settings.max_probes = 4 * 64;   // 全体のベイクに 3 スロット(ブリック 8 個は入らない)
    settings.stream_distance = 2.0f;
    const std::vector<light_probe_volume> volumes = { { .key = 5, .size = glm::vec3( 32.0f, 1.0f, 1.0f ) } };
    const glm::vec3 camera( -16.0f, 0.0f, 0.0f );
    light_probe_planner planner;
    planner.full_bake().start( 7, 5 );
    std::vector<light_probe_bake_brick> first;   // 返していない 1 巡目
    std::vector<u32> finals;
    u32 intermediates = 0;
    bool ambient_seen = false;
    int frames = 0;
    while( frames++ < 500 )
    {
        planner.plan( volumes, at( {}, false, noon, nullptr, camera ), settings );
        CHECK( planner.statistics().bricks <= 4 );
        // 読み戻しは 1 フレーム遅れて返る
        for( const light_probe_bake_brick& b : first )
        {
            planner.full_bake().deliver( 7, 5, b.index, filled_probes( lpf::brick_probes ) );
        }
        first.clear();
        for( const light_probe_bake_brick& b : planner.full_bake().bricks() )
        {
            if( b.final )
            {
                finals.push_back( b.index );
            }
            else
            {
                first.push_back( b );
                ++intermediates;
            }
        }
        // 1 巡目の値から作り直した粗い代わりが、置いていないブリックの表に載る
        ambient_seen = ambient_seen || ( table_of( planner, 0, 6 ) & shader::light_probe_ambient_bit ) != 0;
        if( planner.full_bake().status()->finished )
        {
            break;
        }
    }
    REQUIRE( planner.full_bake().status()->finished );
    CHECK_FALSE( planner.full_bake().status()->failed );
    CHECK( intermediates == 8 );   // すべて 1 巡目を返し
    std::ranges::sort( finals );
    CHECK( finals == std::vector<u32>{ 0, 1, 2, 3, 4, 5, 6, 7 } );   // すべて 2 巡目で終わる
    CHECK( planner.full_bake().status()->done == 8 );
    CHECK( ambient_seen );
}

TEST_CASE( "ライトプローブ: 全体のベイクの間にボリュームが無くなれば失敗にする" )
{
    light_probe_planner planner;
    std::vector<light_probe_volume> volumes = { box( 1 ) };
    planner.full_bake().start( 1, 1 );
    planner.plan( volumes, at( {}, false ), small_settings );
    REQUIRE( planner.full_bake().status() );
    CHECK_FALSE( planner.full_bake().status()->finished );
    volumes[ 0 ].size = glm::vec3( 8.0f, 2.0f, 2.0f );   // 形が変わった(作り直す)
    planner.plan( volumes, at( {}, false ), small_settings );
    REQUIRE( planner.full_bake().status() );
    CHECK( planner.full_bake().status()->finished );
    CHECK( planner.full_bake().status()->failed );
}
