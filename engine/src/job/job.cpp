#include "ne/job/job.h"

#include "ne/core/assert.h"
#include "ne/core/log.h"

#include <TaskScheduler.h>

#include <new>

namespace ne::job
{
    // task の内部: enkiTS のタスクセットとして実行し、task::execute() へ転送する
    struct task::backend final : enki::ITaskSet
    {
        explicit backend( task& owner_, u32 set_size, u32 min_range ) : enki::ITaskSet( set_size, min_range ), owner( owner_ ) {}

        void ExecuteRange( enki::TaskSetPartition partition, uint32_t thread_index ) override
        {
            owner.execute( { partition.start, partition.end }, thread_index );
        }

        task& owner;
    };
    task::task( u32 batch_size, u32 min_range ) noexcept
    {
        static_assert( sizeof( backend ) <= backend_size, "task::backend_size を大きくしてください" );
        static_assert( alignof( backend ) <= alignof( std::max_align_t ) );
        ::new( static_cast<void*>( m_backend ) ) backend( *this, batch_size == 0 ? 1 : batch_size, min_range == 0 ? 1 : min_range );
    }

    task::~task()
    {
        NE_ASSERT( done() );   // 実行中に破棄してはならない
        get_backend().~backend();
    }

    task::backend& task::get_backend() noexcept
    {
        return *std::launder( reinterpret_cast<backend*>( m_backend ) );
    }

    const task::backend& task::get_backend() const noexcept
    {
        return *std::launder( reinterpret_cast<const backend*>( m_backend ) );
    }

    bool task::done() const noexcept
    {
        return get_backend().GetIsComplete();
    }

    void task::set_size( u32 batch_size, u32 min_range ) noexcept
    {
        NE_ASSERT( done() );
        backend& b = get_backend();
        b.m_SetSize = batch_size == 0 ? 1 : batch_size;
        b.m_MinRange = min_range == 0 ? 1 : min_range;
    }

    // ---------------------------------------------------------------------------

    struct scheduler::impl
    {
        enki::TaskScheduler scheduler;
    };

    scheduler::scheduler() : m_impl( std::make_unique<impl>() ) {}

    scheduler::~scheduler()
    {
        m_impl->scheduler.WaitforAllAndShutdown();
    }

    result<std::unique_ptr<scheduler>> scheduler::create( const scheduler_desc& desc )
    {
        std::unique_ptr<scheduler> created( new scheduler() );

        enki::TaskSchedulerConfig config;
        if( desc.worker_threads != 0 )
        {
            config.numTaskThreadsToCreate = desc.worker_threads;
        }
        config.numExternalTaskThreads = desc.external_threads;
        created->m_impl->scheduler.Initialize( config );
        log_info( "ジョブシステム: {} スレッド(ワーカー {}、外部スレッドの枠 {})", created->thread_count(),
                  created->thread_count() - 1 - desc.external_threads, desc.external_threads );
        return created;
    }

    u32 scheduler::thread_count() const noexcept
    {
        return m_impl->scheduler.GetNumTaskThreads();
    }

    bool scheduler::register_external_thread()
    {
        return m_impl->scheduler.RegisterExternalTaskThread();
    }

    void scheduler::unregister_external_thread()
    {
        m_impl->scheduler.DeRegisterExternalTaskThread();
    }

    void scheduler::parallel_for( u32 count, u32 min_range, function_ref<void( range, u32 )> function )
    {
        if( count == 0 )
        {
            return;
        }
        if( min_range == 0 )
        {
            min_range = 1;
        }
        if( count <= min_range )
        {
            function( { 0, count }, m_impl->scheduler.GetThreadNum() );   // 分ける意味がないのでその場で実行する
            return;
        }

        struct parallel_task final : enki::ITaskSet
        {
            parallel_task( u32 set_size, u32 range_size, function_ref<void( range, u32 )> fn )
                : enki::ITaskSet( set_size, range_size ), function( fn )
            {
            }
            void ExecuteRange( enki::TaskSetPartition partition, uint32_t thread_index ) override
            {
                function( { partition.start, partition.end }, thread_index );
            }
            function_ref<void( range, u32 )> function;
        };

        parallel_task work( count, min_range, function );
        m_impl->scheduler.AddTaskSetToPipe( &work );
        m_impl->scheduler.WaitforTask( &work );
    }

    void scheduler::submit( task& work )
    {
        NE_ASSERT( work.done() );   // 実行中のものを再投入してはならない
        m_impl->scheduler.AddTaskSetToPipe( &work.get_backend() );
    }

    void scheduler::wait( const task& work )
    {
        m_impl->scheduler.WaitforTask( &work.get_backend() );
    }
}
