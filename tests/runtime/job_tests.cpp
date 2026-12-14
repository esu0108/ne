// ジョブシステム(ne::job): parallel_for、task、入れ子、ECS のコンポーネントを並列に書き換える形

#include "ne/job/job.h"
#include "ne/scene/scene.h"

#include <doctest/doctest.h>

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <atomic>
#include <vector>

using namespace ne;

namespace
{
    std::unique_ptr<job::scheduler> make_scheduler() { return job::scheduler::create( { .worker_threads = 4 } ).value(); }

    bool all_equal( const std::vector<std::atomic<int>>& counts, int expected )
    {
        return std::all_of( counts.begin(), counts.end(), [ & ]( const std::atomic<int>& c ) { return c == expected; } );
    }

    // 範囲の要素を数え、その中で入れ子の parallel_for を呼ぶ task
    class counting_task final : public job::task
    {
    public:
        counting_task( std::vector<std::atomic<int>>& hits, job::scheduler& jobs )
            : job::task( static_cast<u32>( hits.size() ), 7 ), m_hits( hits ), m_jobs( jobs )
        {
        }

        std::atomic<int> bad_thread_index = 0;
        std::atomic<int> bad_nested_sum = 0;

        void execute( job::range items, u32 thread_index ) override
        {
            if( thread_index >= m_jobs.thread_count() )
            {
                ++bad_thread_index;
            }
            for( u32 i = items.begin; i < items.end; ++i )
            {
                m_hits[ i ].fetch_add( 1, std::memory_order_relaxed );
            }
            std::atomic<u32> nested = 0;
            m_jobs.parallel_for( 100, 10, [ & ]( job::range r, u32 ) { nested += r.end - r.begin; } );
            if( nested != 100 )
            {
                ++bad_nested_sum;
            }
        }

    private:
        std::vector<std::atomic<int>>& m_hits;
        job::scheduler& m_jobs;
    };
}

TEST_CASE( "parallel_for は、どの大きさ・最小の範囲でも、すべての要素をちょうど1回ずつ処理する" )
{
    const auto jobs = make_scheduler();
    for( const u32 count : { 0u, 1u, 5u, 256u, 1000u, 100003u } )
    {
        for( const u32 min_range : { 1u, 3u, 256u, 5000u } )
        {
            CAPTURE( count );
            CAPTURE( min_range );
            std::vector<std::atomic<int>> hits( count );
            std::atomic<int> bad_ranges = 0;
            jobs->parallel_for( count, min_range, [ & ]( job::range r, u32 thread_index ) {
                if( r.begin >= r.end || r.end > count || thread_index >= jobs->thread_count() )
                {
                    ++bad_ranges;
                }
                for( u32 i = r.begin; i < r.end; ++i )
                {
                    ++hits[ i ];
                }
            } );
            CHECK( bad_ranges == 0 );
            CHECK( all_equal( hits, 1 ) );
        }
    }
}

TEST_CASE( "task: 2つを同時に投入して待つ。中で入れ子の parallel_for を呼べる" )
{
    const auto jobs = make_scheduler();
    for( int round = 0; round < 50; ++round )
    {
        std::vector<std::atomic<int>> hits( 997 );
        counting_task a( hits, *jobs );
        counting_task b( hits, *jobs );
        jobs->submit( a );
        jobs->submit( b );
        jobs->wait( a );
        jobs->wait( b );
        REQUIRE( a.done() );
        REQUIRE( b.done() );
        CHECK( all_equal( hits, 2 ) );
        CHECK( a.bad_thread_index + b.bad_thread_index == 0 );
        CHECK( a.bad_nested_sum + b.bad_nested_sum == 0 );
    }
}

TEST_CASE( "サンプルと同じ形: コンポーネントを並列に書き換え、変更の通知はまとめて出す" )
{
    struct spin
    {
        glm::vec3 axis;
        float speed;
        float phase;
    };

    const auto jobs = make_scheduler();
    scene::scene world;
    entt::registry& registry = world.registry();
    for( int i = 0; i < 3000; ++i )
    {
        const entt::entity e = registry.create();
        registry.emplace<scene::transform>( e );
        if( i % 3 != 0 )
        {
            registry.emplace<spin>( e, spin{ glm::vec3( 0, 1, 0 ), 1.0f + static_cast<float>( i % 7 ), static_cast<float>( i ) } );
        }
    }
    for( int frame = 0; frame < 200; ++frame )
    {
        auto view = registry.view<spin, scene::transform>();
        const auto& spins = registry.storage<spin>();
        const entt::entity* entities = spins.data();
        jobs->parallel_for( static_cast<u32>( spins.size() ), 256, [ & ]( job::range r, u32 ) {
            for( u32 i = r.begin; i < r.end; ++i )
            {
                auto [ s, t ] = view.get<spin, scene::transform>( entities[ i ] );
                t.rotation = glm::angleAxis( s.phase + static_cast<float>( frame ) * 0.01f * s.speed, s.axis );
            }
        } );
        for( const entt::entity e : view )
        {
            registry.patch<scene::transform>( e );
        }
    }

    // spin を持つものは最後のフレームの回転、持たないものは初期値のまま
    int wrong = 0;
    for( const auto [ e, t ] : registry.view<scene::transform>().each() )
    {
        const spin* s = registry.try_get<spin>( e );
        const glm::quat expected = s ? glm::angleAxis( s->phase + 199.0f * 0.01f * s->speed, s->axis ) : glm::quat( 1, 0, 0, 0 );
        wrong += t.rotation == expected ? 0 : 1;
    }
    CHECK( wrong == 0 );
}
