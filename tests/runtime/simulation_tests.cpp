#include "ne/scene/components.h"
#include "ne/scene/simulation.h"

#include <doctest/doctest.h>

using namespace ne;

TEST_SUITE( "simulation" )
{
    TEST_CASE( "実時間を固定ステップに分け、端数を補間係数にする" )
    {
        scene::simulation sim( { .step = 0.01 } );

        scene::simulation_frame f = sim.advance( 0.025 );
        CHECK( f.steps == 2 );
        CHECK( f.step == doctest::Approx( 0.01 ) );
        CHECK( f.alpha == doctest::Approx( 0.5f ) );
        CHECK( sim.step_count() == 2 );
        CHECK( sim.time() == doctest::Approx( 0.02 ) );
        CHECK( sim.render_time() == doctest::Approx( 0.015 ) );   // 1 ステップ目と2ステップ目の真ん中

        // 端数は次のフレームに持ち越す
        f = sim.advance( 0.006 );
        CHECK( f.steps == 1 );
        CHECK( f.alpha == doctest::Approx( 0.1f ).epsilon( 1e-3 ) );
        CHECK( sim.step_count() == 3 );

        // ステップに満たない時間ではステップを進めない
        f = sim.advance( 0.002 );
        CHECK( f.steps == 0 );
        CHECK( f.alpha == doctest::Approx( 0.3f ).epsilon( 1e-3 ) );
    }

    TEST_CASE( "描画のフレームレートが違っても、同じ時間で同じステップ数になる" )
    {
        scene::simulation fast( { .step = 1.0 / 60.0 } );
        scene::simulation slow( { .step = 1.0 / 60.0 } );
        u64 fast_steps = 0;
        u64 slow_steps = 0;
        for( int i = 0; i < 1000; ++i )
        {
            fast_steps += fast.advance( 1.0 / 1000.0 ).steps;   // 1000 fps で1秒
        }
        for( int i = 0; i < 30; ++i )
        {
            slow_steps += slow.advance( 1.0 / 30.0 ).steps;   // 30 fps で1秒
        }
        CHECK( fast_steps == fast.step_count() );
        CHECK( slow_steps == slow.step_count() );
        // 丸め誤差で境目のステップが前後するのは許す
        CHECK( fast_steps >= 59 );
        CHECK( fast_steps <= 60 );
        CHECK( slow_steps >= 59 );
        CHECK( slow_steps <= 60 );
    }

    TEST_CASE( "1フレームのステップ数は上限で止め、超えた分は捨てる" )
    {
        scene::simulation sim( { .step = 0.01, .max_steps_per_frame = 4 } );
        scene::simulation_frame f = sim.advance( 1.0 );   // デバッガーで止めていた、など
        CHECK( f.steps == 4 );
        CHECK( f.alpha >= 0.0f );
        CHECK( f.alpha <= 1.0f );

        // 捨てた分を後から追いかけない
        f = sim.advance( 0.0 );
        CHECK( f.steps == 0 );
    }

    TEST_CASE( "負の時間は無視する" )
    {
        scene::simulation sim( { .step = 0.01 } );
        CHECK( sim.advance( -1.0 ).steps == 0 );
        CHECK( sim.step_count() == 0 );
        CHECK( sim.render_time() == 0.0 );
    }

    TEST_CASE( "一時停止中は進まず、コマ送りで1ステップだけ進む" )
    {
        scene::simulation sim( { .step = 0.01 } );
        (void)sim.advance( 0.015 );
        const float alpha = sim.advance( 0.0 ).alpha;

        sim.set_paused( true );
        scene::simulation_frame f = sim.advance( 1.0 );
        CHECK( f.steps == 0 );
        CHECK( f.alpha == doctest::Approx( alpha ) );   // 補間係数もそのまま(画面が止まる)
        CHECK( sim.step_count() == 1 );

        sim.request_single_step();
        f = sim.advance( 1.0 );
        CHECK( f.steps == 1 );
        CHECK( sim.step_count() == 2 );
        CHECK( sim.advance( 1.0 ).steps == 0 );   // 1 回だけ

        // 動いているときのコマ送りの要求は残らない
        sim.set_paused( false );
        sim.request_single_step();
        (void)sim.advance( 0.0 );
        sim.set_paused( true );
        CHECK( sim.advance( 0.0 ).steps == 0 );

        // 止めていた間の実時間は積まない
        sim.set_paused( false );
        CHECK( sim.advance( 0.004 ).steps == 0 );
    }

    TEST_CASE( "skip: 実行しなかった advance() を無かったことにする" )
    {
        scene::simulation sim( { .step = 0.01 } );
        (void)sim.advance( 0.005 );
        const scene::simulation_frame f = sim.advance( 0.022 );
        REQUIRE( f.steps == 2 );
        sim.skip( f );
        CHECK( sim.step_count() == 0 );
        CHECK( sim.advance( 0.0 ).alpha == doctest::Approx( 0.5f ) );   // 積んだ時間も戻る
    }

    TEST_CASE( "時間の速さを掛ける" )
    {
        scene::simulation sim( { .step = 0.01 } );
        sim.set_time_scale( 0.5 );
        CHECK( sim.advance( 0.04 ).steps == 2 );
        sim.set_time_scale( 0.0 );
        CHECK( sim.advance( 1.0 ).steps == 0 );
    }

    TEST_CASE( "transform の補間" )
    {
        const scene::transform a{ .position = glm::vec3( 0.0f ), .scale = glm::vec3( 1.0f ) };
        const scene::transform b{ .position = glm::vec3( 2.0f, 0.0f, 0.0f ),
                                  .rotation = glm::angleAxis( glm::radians( 90.0f ), glm::vec3( 0.0f, 1.0f, 0.0f ) ),
                                  .scale = glm::vec3( 3.0f ) };
        const scene::transform m = scene::interpolate( a, b, 0.5f );
        CHECK( m.position.x == doctest::Approx( 1.0f ) );
        CHECK( m.scale.y == doctest::Approx( 2.0f ) );
        CHECK( glm::angle( m.rotation ) == doctest::Approx( glm::radians( 45.0f ) ) );

        // 符号が逆の四元数(同じ向き)の間では回らない
        const scene::transform c{ .rotation = -b.rotation };
        const scene::transform n = scene::interpolate( scene::transform{ .rotation = b.rotation }, c, 0.5f );
        CHECK( std::abs( glm::dot( n.rotation, b.rotation ) ) == doctest::Approx( 1.0f ) );

        CHECK( scene::interpolate( a, b, 0.0f ).position.x == doctest::Approx( 0.0f ) );
        CHECK( scene::interpolate( a, b, 1.0f ).position.x == doctest::Approx( 2.0f ) );
    }
}
