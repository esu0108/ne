// 描画スレッドの外から頼む GPU の作業(ne::app::gpu_work): 記録の時点、完了を知らせる時点、止めたときの扱い

#include "ne/app/gpu_work.h"
#include "ne/rhi/types.h"

#include "app/gpu_work_frames.h"
#include "support/wait.h"

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <future>
#include <thread>

using namespace ne;
using app::gpu_work_frames;

namespace
{
    // 記録したことだけを数える(偽の記録。コマンドリストは使わない)
    void count_records( app::gpu_work& work, u64 frame, u32& recorded )
    {
        gpu_work_frames::process( work, frame, [ & ]( const app::gpu_work::record_function& ) { ++recorded; } );
    }

    // 頼んだスレッドの run() が戻るまで(または待ちきれなくなるまで)、描画スレッドの代わりにフレームを進める。戻ったフレームを返す
    u64 drive_frames( app::gpu_work& work, std::future<bool>& done, u32& recorded, u64 first_frame = 0 )
    {
        for( u64 frame = first_frame; frame < first_frame + 1000; ++frame )
        {
            count_records( work, frame, recorded );
            if( done.wait_for( std::chrono::milliseconds( 200 ) ) == std::future_status::ready )
            {
                return frame;
            }
        }
        return ~0ull;
    }

    // run() が頼みを列に入れるまで待つ
    void wait_pending( const app::gpu_work& work )
    {
        test::pump_until( [ &work ] { return gpu_work_frames::pending( work ); },
                          [] { std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) ); } );
    }

    std::future<bool> request_async( app::gpu_work& work )
    {
        return std::async( std::launch::async, [ &work ] { return work.run( []( rhi::command_context& ) {} ); } );
    }
}

TEST_CASE( "gpu_work: 記録したフレームを GPU が終えたら run() が true で戻る" )
{
    app::gpu_work work;
    std::atomic<int> woken = 0;
    gpu_work_frames::open( work, [ & ] { ++woken; } );
    std::future<bool> done = request_async( work );
    wait_pending( work );
    CHECK( woken.load() == 1 );   // 頼んだらフレームを回すために起こす

    u32 recorded = 0;
    const u64 start = 10;
    const u64 finished = drive_frames( work, done, recorded, start );
    CHECK( recorded == 1 );   // 1 度だけ記録する
    CHECK( finished == start + rhi::frames_in_flight );   // 記録したフレームを GPU が終えたのは frames_in_flight フレーム後
    CHECK( done.get() );
    CHECK_FALSE( gpu_work_frames::pending( work ) );
    gpu_work_frames::close( work );
}

TEST_CASE( "gpu_work: 記録する前に止めると false、記録した後なら true" )
{
    SUBCASE( "記録する前" )
    {
        app::gpu_work work;
        std::future<bool> done = request_async( work );
        wait_pending( work );
        gpu_work_frames::close( work );
        CHECK_FALSE( done.get() );
    }
    SUBCASE( "記録した後(GPU を待ち終えてから止める)" )
    {
        app::gpu_work work;
        std::future<bool> done = request_async( work );
        wait_pending( work );
        u32 recorded = 0;
        count_records( work, 0, recorded );
        CHECK( recorded == 1 );
        gpu_work_frames::close( work );
        CHECK( done.get() );
    }
}

TEST_CASE( "gpu_work: 止めている間の run() はすぐ false。open() すると受け付ける" )
{
    app::gpu_work work;
    gpu_work_frames::close( work );
    CHECK_FALSE( work.run( []( rhi::command_context& ) {} ) );
    CHECK_FALSE( gpu_work_frames::pending( work ) );

    gpu_work_frames::open( work, {} );
    std::future<bool> done = request_async( work );
    wait_pending( work );
    u32 recorded = 0;
    CHECK( drive_frames( work, done, recorded ) != ~0ull );
    CHECK( done.get() );
}

TEST_CASE( "gpu_work: 複数のスレッドの頼みを、それぞれ 1 度ずつ記録する" )
{
    app::gpu_work work;
    constexpr int count = 4;
    std::future<bool> done[ count ];
    for( std::future<bool>& f : done )
    {
        f = request_async( work );
    }
    u32 recorded = 0;
    for( u64 frame = 0; frame < 1000; ++frame )
    {
        count_records( work, frame, recorded );
        bool all = true;
        for( std::future<bool>& f : done )
        {
            all = all && f.wait_for( std::chrono::milliseconds( 1 ) ) == std::future_status::ready;
        }
        if( all )
        {
            break;
        }
    }
    CHECK( recorded == count );
    for( std::future<bool>& f : done )
    {
        CHECK( f.get() );
    }
}

TEST_CASE( "gpu_work: 記録の関数の中からほかの頼みを出しても止まらない(記録はロックの外)" )
{
    app::gpu_work work;
    std::future<bool> outer = request_async( work );
    wait_pending( work );
    std::future<bool> inner;
    u64 frame = 0;
    // 1 つ目を記録する間に 2 つ目を頼み、列に入るまで待つ(ロックを持ったまま記録すると、ここで止まる)
    gpu_work_frames::process( work, frame++, [ & ]( const app::gpu_work::record_function& ) {
        inner = request_async( work );
        wait_pending( work );
    } );
    u32 recorded = 0;
    for( ; frame < 1000; ++frame )
    {
        count_records( work, frame, recorded );
        if( inner.wait_for( std::chrono::milliseconds( 1 ) ) == std::future_status::ready )
        {
            break;
        }
    }
    CHECK( recorded == 1 );   // 2 つ目
    CHECK( outer.get() );
    CHECK( inner.get() );
}
