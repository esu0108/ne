// render::light_probe_planner の外したブリック: スロットに残して戻す(待機)、取り上げられた後は読み戻した値(CPU)から戻す

#include "light_probe_support.h"

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;
using namespace ne::render::light_probe_test;

namespace
{
    // 32 × 1 × 1(間隔 1)= ブリック 8 個(x = -16 から 4 m ずつ)。カメラの周り 1 m だけを置くので、ブリックの真ん中に立てば 1 つだけ
    constexpr u64 long_key = 5;
    const glm::vec3 long_size( 32.0f, 1.0f, 1.0f );

    glm::vec3 center_of_brick( u32 brick ) { return glm::vec3( -14.0f + 4.0f * static_cast<float>( brick ), 0.0f, 0.0f ); }

    light_probe_settings cache_settings()
    {
        light_probe_settings s = small_settings;
        s.max_probes = 2 * 64;   // 2 スロット
        s.stream_distance = 1.0f;
        s.max_updates = 64;
        s.bounces = 1;
        s.relocation_passes = 0;
        return s;
    }

    struct cache_fixture
    {
        light_probe_planner planner;
        light_probe_settings settings = cache_settings();
        std::vector<light_probe_volume> volumes = { { .key = long_key, .size = long_size } };
        std::vector<lpf::static_signature> added;

        void plan( u32 brick )
        {
            light_probe_planner::scene_state state = at( {}, false, noon, nullptr, center_of_brick( brick ) );
            state.statics_added = added;
            planner.plan( volumes, state, settings );
            added.clear();
        }

        // ベイクを待つものが無くなるまで
        void settle( u32 brick )
        {
            for( int i = 0; i < 20; ++i )
            {
                plan( brick );
                if( planner.updates().empty() && planner.uploads().empty() )
                {
                    return;
                }
            }
            FAIL( "ベイクが終わらない" );
        }

        std::vector<u32> resident() const
        {
            std::vector<u32> out;
            for( const light_probe_resident_brick& b : planner.resident( long_key ) )
            {
                out.push_back( b.index );
            }
            return out;
        }
    };
}

TEST_CASE( "ライトプローブの外したブリック: スロットに残して、戻ってきたら送り直さずベイクもしない。待機中の静的な物の変化は近くだけ" )
{
    cache_fixture f;
    f.settle( 0 );
    REQUIRE( f.resident() == std::vector<u32>{ 0 } );

    // 離れる: 0 は待機(ファイルと値が違い、ベイクが終わっているので読み戻す)
    f.plan( 2 );
    CHECK( f.resident() == std::vector<u32>{ 2 } );
    CHECK( f.planner.statistics().parked == 1 );
    REQUIRE( f.planner.evictions().size() == 1 );
    CHECK( f.planner.evictions()[ 0 ].key == long_key );
    CHECK( f.planner.evictions()[ 0 ].brick == 0 );
    CHECK( table_of( f.planner, 0, 0 ) == shader::light_probe_no_slot );   // 待機中は表に載せない
    f.settle( 2 );

    // 戻る: 0 は待機のスロットから(送り直さない・ベイクしない)。2 が待機に入る
    f.plan( 0 );
    CHECK( f.resident() == std::vector<u32>{ 0 } );
    CHECK( f.planner.uploads().empty() );
    CHECK( f.planner.updates().empty() );
    CHECK( f.planner.statistics().parked == 1 );

    // 待機中(2)の近くに静的な物を足すと、戻ったときにその近くだけをベイクし直す
    f.added = { static_signature_of( center_of_brick( 2 ) + glm::vec3( 1.5f, 0.0f, 0.0f ), 0.1f, 7 ) };
    f.plan( 0 );
    CHECK( f.planner.updates().empty() );   // 2 は置いていない
    f.plan( 2 );
    const std::vector<u32> rebaked = updated( f.planner );
    CHECK_FALSE( rebaked.empty() );
    CHECK( rebaked.size() < 4 );   // 2 の 4 つのプローブのうち近いものだけ
}

TEST_CASE( "ライトプローブの外したブリック: スロットを取り上げられたら、読み戻した値(CPU)から戻す。範囲を知らされたら捨てる" )
{
    cache_fixture f;
    f.settle( 0 );
    f.plan( 2 );
    REQUIRE( f.planner.evictions().size() == 1 );
    const light_probe_eviction evicted = f.planner.evictions()[ 0 ];
    const std::vector<std::byte> values = filled_probes( lpf::brick_probes );
    f.planner.store_evicted( evicted.key, evicted.brick, values );   // 読み戻した値(テストのマーク)
    f.settle( 2 );
    f.plan( 4 );   // スロットが足りない: 一番古い待機(0)を取り上げる
    f.settle( 4 );
    CHECK( f.planner.statistics().cached == 1 );
    CHECK( table_of( f.planner, 0, 0 ) == ( shader::light_probe_no_slot | shader::light_probe_ambient_bit ) );   // 読み戻した値の粗い代わり

    // 0 へ戻る: CPU の値を送り、ベイクしない
    f.plan( 0 );
    REQUIRE( f.planner.uploads().size() == 1 );
    CHECK( marker_of( f.planner.uploads()[ 0 ].bytes, 5 ) == 5u );
    CHECK( f.planner.updates().empty() );
    CHECK( f.planner.statistics().cached == 0 );   // 取り出した

    // また離れて、読み戻した値を入れてから範囲を知らせる: 捨てるので、戻るとベイクする
    f.settle( 0 );
    f.plan( 2 );
    for( const light_probe_eviction& e : f.planner.evictions() )
    {
        f.planner.store_evicted( e.key, e.brick, values );
    }
    f.settle( 2 );
    f.plan( 4 );
    f.settle( 4 );
    REQUIRE( f.planner.statistics().cached >= 1 );
    f.planner.invalidate_region( center_of_brick( 0 ), 0.5f );
    f.plan( 4 );
    f.plan( 0 );
    CHECK_FALSE( f.planner.updates().empty() );
}

TEST_CASE( "ライトプローブの外したブリック: ファイルと同じ値のブリックと、cache_bytes が 0 のときは読み戻さない" )
{
    probe_files files;
    box_file{ .volume = guid{ 9, 30 }, .brick = guid{ 9, 130 } }.add_to( files );
    files.finish();
    const std::vector<light_probe_volume> volumes = { box( 3, files.load( guid{ 9, 30 } ) ) };
    light_probe_settings settings = small_settings;
    settings.stream_distance = 1.0f;
    light_probe_planner planner;
    planner.plan( volumes, at( {}, false, noon, &*files.bricks ), settings );
    files.finish_loads();
    for( int i = 0; i < 4; ++i )
    {
        planner.plan( volumes, at( {}, false, noon, &*files.bricks ), settings );
    }
    REQUIRE( planner.updates().empty() );
    planner.plan( volumes, at( {}, false, noon, &*files.bricks, glm::vec3( 100.0f, 0.0f, 0.0f ) ), settings );
    CHECK( planner.statistics().parked == 1 );
    CHECK( planner.evictions().empty() );   // ファイルと同じ

    cache_fixture f;
    f.settings.cache_bytes = 0;
    f.settle( 0 );
    f.plan( 2 );
    CHECK( f.planner.statistics().parked == 1 );
    CHECK( f.planner.evictions().empty() );
}
