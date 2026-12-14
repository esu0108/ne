// rhi::device(D3D12)の GPU の時間の計測(タイムスタンプのクエリ。frames_in_flight 後に読み戻す)

#include "rhi/device_impl.h"

#include "ne/core/log.h"

#include <D3D12MemAlloc.h>

namespace ne::rhi
{
    gpu_timer_results device::timer_results() const noexcept
    {
        return { m_impl->timers.completed_frame, m_impl->timers.completed_ms, m_impl->timers.completed_begin_ms };
    }

    double device::gpu_frame_time_ms() const noexcept
    {
        const std::vector<float>& completed = m_impl->timers.completed_ms;
        return completed.empty() ? 0.0 : completed[ 0 ];   // フレームのタイマーは各フレームの最初のタイマー
    }

    void device::impl::create_timers()
    {
        constexpr u32 query_count = 2 * max_gpu_timers * frames_in_flight;

        D3D12_QUERY_HEAP_DESC heap_desc = {};
        heap_desc.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
        heap_desc.Count = query_count;
        if( FAILED( d3d->CreateQueryHeap( &heap_desc, IID_PPV_ARGS( timers.heap.put() ) ) ) )
        {
            return;
        }

        D3D12MA::ALLOCATION_DESC allocation_desc = {};
        allocation_desc.HeapType = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC buffer = {};
        buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width = sizeof( u64 ) * query_count;
        buffer.Height = 1;
        buffer.DepthOrArraySize = 1;
        buffer.MipLevels = 1;
        buffer.SampleDesc = { 1, 0 };
        buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        constexpr const char* names[] = { "ne.gpu_timers.graphics", "ne.gpu_timers.compute" };
        for( u32 i = 0; i < 2; ++i )
        {
            void* mapped = nullptr;
            if( FAILED( allocator->CreateResource( &allocation_desc, &buffer, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, &timers.allocation[ i ],
                                                   IID_PPV_ARGS( timers.readback[ i ].put() ) ) ) ||
                FAILED( timers.readback[ i ]->Map( 0, nullptr, &mapped ) ) )
            {
                timers.heap.reset();   // 計測なし(作ったバッファは破棄のときに解放する)
                return;
            }
            timers.ticks[ i ] = static_cast<const u64*>( mapped );
            set_debug_name( timers.readback[ i ].get(), names[ i ] );
        }

        const queue_type timed_queues[] = { queue_type::graphics, queue_type::compute };
        for( u32 i = 0; i < 2; ++i )
        {
            UINT64 frequency = 0;
            if( SUCCEEDED( get_queue( timed_queues[ i ] ).native()->GetTimestampFrequency( &frequency ) ) )
            {
                timers.ticks_per_ms[ i ] = static_cast<double>( frequency ) / 1000.0;
            }
        }
        LARGE_INTEGER qpc_frequency = {};
        if( QueryPerformanceFrequency( &qpc_frequency ) )
        {
            timers.cpu_ticks_per_ms = static_cast<double>( qpc_frequency.QuadPart ) / 1000.0;
        }
    }

    void device::impl::calibrate_timers( timer_frame& frame )
    {
        frame.calibrated = false;
        if( !timers.heap || timers.cpu_ticks_per_ms <= 0.0 )
        {
            return;
        }
        const queue_type timed_queues[] = { queue_type::graphics, queue_type::compute };
        for( u32 i = 0; i < 2; ++i )
        {
            UINT64 gpu = 0;
            UINT64 cpu = 0;
            if( FAILED( get_queue( timed_queues[ i ] ).native()->GetClockCalibration( &gpu, &cpu ) ) )
            {
                return;
            }
            frame.gpu_calibration[ i ] = gpu;
            frame.cpu_calibration[ i ] = cpu;
        }
        frame.calibrated = true;
    }

    void device::impl::collect_timers()
    {
        timer_frame& frame = timers.frames[ frame_index ];
        timers.completed_ms.clear();
        timers.completed_begin_ms.clear();
        if( timers.heap && frame.frame_number != ~0ull )
        {
            // 開始の時刻: キューのタイムスタンプを CPU の時計(ミリ秒)に直して比べる。合わせが無ければキューの時計のまま
            const auto to_ms = [ & ]( u32 queue, u64 ticks ) {
                const double ticks_per_ms = timers.ticks_per_ms[ queue ];
                if( ticks_per_ms <= 0.0 )
                {
                    return 0.0;
                }
                if( !frame.calibrated )
                {
                    return static_cast<double>( ticks ) / ticks_per_ms;
                }
                const double gpu_ms = ( static_cast<double>( ticks ) - static_cast<double>( frame.gpu_calibration[ queue ] ) ) / ticks_per_ms;
                return static_cast<double>( frame.cpu_calibration[ queue ] ) / timers.cpu_ticks_per_ms + gpu_ms;
            };
            double origin = 0.0;
            for( u32 i = 0; i < frame.count; ++i )
            {
                const u32 queue = frame.compute[ i ];
                const u64* ticks = timers.ticks[ queue ] + timer_query( i );   // 計ったキューのバッファ
                const u64 begin = ticks[ 0 ];
                const u64 end = ticks[ 1 ];
                const double ticks_per_ms = timers.ticks_per_ms[ queue ];
                const bool valid = end >= begin && ticks_per_ms > 0.0;
                timers.completed_ms.push_back( valid ? static_cast<float>( static_cast<double>( end - begin ) / ticks_per_ms ) : 0.0f );
                const double start = valid ? to_ms( queue, begin ) : 0.0;
                if( i == 0 )
                {
                    origin = start;   // 最初のタイマー(フレーム全体)の開始が 0
                }
                timers.completed_begin_ms.push_back( valid ? static_cast<float>( start - origin ) : 0.0f );
            }
            timers.completed_frame = frame.frame_number;
        }
        frame.frame_number = frame_number;
        frame.count = 0;
        calibrate_timers( frame );
    }

    gpu_timer device::impl::begin_timer( ID3D12GraphicsCommandList* list, bool compute )
    {
        timer_frame& frame = timers.frames[ frame_index ];
        if( !timers.heap || frame.count >= max_gpu_timers )
        {
            return {};
        }
        const gpu_timer timer{ frame.count++ };
        frame.compute[ timer.index ] = compute ? 1 : 0;
        list->EndQuery( timers.heap.get(), D3D12_QUERY_TYPE_TIMESTAMP, timer_query( timer.index ) );
        return timer;
    }

    void device::impl::end_timer( ID3D12GraphicsCommandList* list, gpu_timer timer )
    {
        if( !timer )
        {
            return;
        }
        const u32 query = timer_query( timer.index );
        list->EndQuery( timers.heap.get(), D3D12_QUERY_TYPE_TIMESTAMP, query + 1 );
        list->ResolveQueryData( timers.heap.get(), D3D12_QUERY_TYPE_TIMESTAMP, query, 2,
                                timers.readback[ timers.frames[ frame_index ].compute[ timer.index ] ].get(), sizeof( u64 ) * query );
    }
}
