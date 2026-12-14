// 3 段のフレームパイプライン(ne::app::run_frame_pipeline): パケットの受け渡しの順と、停止の仕方

#include "support/fake_platform.h"

#include "ne/app/frame_pipeline.h"
#include "ne/job/job.h"

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <random>
#include <thread>

using namespace ne;

namespace
{
    enum packet_state : int
    {
        free_packet,
        writing,     // ゲームが書いている
        written,     // 書き終わり
        reading,     // 描画が読んでいる
    };

    std::unique_ptr<job::scheduler> make_scheduler()
    {
        return job::scheduler::create( { .worker_threads = 3, .external_threads = 2 } ).value();
    }
}

TEST_CASE( "ゲームは描画が読み終わったパケットだけに書き、描画はフレームの順に1つずつ読む" )
{
    test::reset_message_loop();
    const auto jobs = make_scheduler();

    std::atomic<int> state[ 2 ] = { free_packet, free_packet };
    u64 written_frame[ 2 ] = { ~0ull, ~0ull };
    std::atomic<u64> rendered_until = 0;
    std::atomic<u64> games = 0;
    std::atomic<u64> renders = 0;
    std::atomic<int> violations = 0;
    u64 last_render = ~0ull;
    std::mt19937 game_rng( 1 );
    std::mt19937 render_rng( 2 );
    const auto start = std::chrono::steady_clock::now();

    const auto game = [ & ]( u64 frame, u32 packet ) -> bool {
        violations += packet != frame % 2;
        violations += state[ packet ].exchange( writing ) != free_packet;   // 描画が読み終わったパケットだけ
        violations += frame >= rendered_until.load() + 2;                  // ゲームは描画の1フレーム先まで
        std::atomic<u32> sum = 0;
        jobs->parallel_for( 1000, 50, [ & ]( job::range r, u32 ) { sum += r.end - r.begin; } );   // ゲームスレッドから使える
        violations += sum != 1000;
        std::this_thread::sleep_for( std::chrono::microseconds( game_rng() % 800 ) );
        written_frame[ packet ] = frame;
        state[ packet ] = written;
        ++games;
        return true;
    };
    const auto render_frame = [ & ]( u64 frame, u32 packet ) {
        violations += state[ packet ].exchange( reading ) != written;
        violations += written_frame[ packet ] != frame;
        violations += last_render == ~0ull ? frame != 0 : frame != last_render + 1;
        last_render = frame;
        std::atomic<u32> sum = 0;
        jobs->parallel_for( 500, 50, [ & ]( job::range r, u32 ) { sum += r.end - r.begin; } );
        violations += sum != 500;
        std::this_thread::sleep_for( std::chrono::microseconds( render_rng() % 800 ) );
        state[ packet ] = free_packet;
        rendered_until = frame + 1;
        ++renders;
    };
    const auto main_tick = [ & ]() -> bool {
        if( std::chrono::steady_clock::now() - start < std::chrono::seconds( 1 ) )
        {
            return true;
        }
        test::allow_message_loop_to_end();   // 停止を求めた後なので、スレッドの終了を待ってよい
        return false;
    };

    app::run_frame_pipeline( *jobs, { game, render_frame, main_tick } );

    MESSAGE( "ゲーム " << games.load() << " フレーム、描画 " << renders.load() << " フレーム" );
    CHECK( violations == 0 );
    CHECK( games > 10 );
    CHECK( games == renders );   // 書き終わったパケットはすべて描画された
}

TEST_CASE( "ゲームが false を返すと、書き終わったところまで描画して止まる" )
{
    test::reset_message_loop();
    const auto jobs = make_scheduler();
    std::atomic<u64> rendered = 0;
    std::atomic<int> violations = 0;

    const auto game = [ & ]( u64 frame, u32 ) -> bool {
        if( frame == 50 )
        {
            test::allow_message_loop_to_end();
            return false;
        }
        return true;
    };
    const auto render_frame = [ & ]( u64 frame, u32 ) {
        violations += frame != rendered;
        ++rendered;
    };
    const auto main_tick = [] { return true; };

    app::run_frame_pipeline( *jobs, { game, render_frame, main_tick } );
    CHECK( violations == 0 );
    CHECK( rendered == 50 );
}
