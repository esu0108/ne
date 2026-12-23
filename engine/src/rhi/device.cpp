// rhi::device(D3D12): 作成と破棄、遅延解放、フレームの流れ(コマンドリストを開く → 送る → 表示)。
// 初期化の段は device_init.cpp、パイプラインと command signature は device_pipelines.cpp、GPU タイマーは device_timers.cpp

#include "rhi/device_impl.h"
#include "rhi/swap_chain_impl.h"

#include "ne/core/log.h"

#include <D3D12MemAlloc.h>

#include <algorithm>

namespace ne::rhi
{
    device::impl::impl() : context( context_impl ), compute_context( compute_context_impl )
    {
        context_impl.owner = this;
        compute_context_impl.owner = this;
        compute_context_impl.compute_list = true;
        compute_context_impl.compute = true;
    }

    device::impl::~impl()
    {
        if( d3d )
        {
            for( queue& q : queues )
            {
                if( q.native() )
                {
                    q.wait( q.signal() );
                }
            }
        }

        pipelines.clear();
        command_signatures.clear();
        buffers.for_each( [ & ]( buffer_handle, buffer_entry& e ) {
            defer_release( release_of( e ) );
            e.resource.reset();
        } );
        buffers.clear();
        textures.for_each( [ & ]( texture_handle, texture_entry& e ) {
            defer_release( release_of( e ) );
            e.resource.reset();
        } );
        textures.clear();
        acceleration_structures.for_each( [ & ]( acceleration_structure_handle, acceleration_structure_entry& e ) {
            defer_release( release_of( e ) );
            e.resource.reset();
        } );
        acceleration_structures.clear();
        memories.for_each( [ & ]( memory_handle, memory_entry& e ) {
            defer_release( {}, e.allocation );
            e.allocation = nullptr;
        } );
        memories.clear();
        if( constants.resource )
        {
            defer_release( com_ptr<IUnknown>( constants.resource.get() ), constants.allocation );
            constants.resource.reset();
            constants.allocation = nullptr;
        }
        for( u32 i = 0; i < timers.readback.size(); ++i )
        {
            if( !timers.readback[ i ] )
            {
                continue;
            }
            defer_release( com_ptr<IUnknown>( timers.readback[ i ].get() ), timers.allocation[ i ] );
            timers.readback[ i ].reset();
            timers.allocation[ i ] = nullptr;
            timers.ticks[ i ] = nullptr;
        }
        timers.heap.reset();
        process_deferred( true );

        if( info_queue && info_queue_cookie != 0 )
        {
            info_queue->UnregisterMessageCallback( info_queue_cookie );
        }
        if( allocator )
        {
            allocator->Release();
            allocator = nullptr;
        }
    }

    void device::impl::defer_release( deferred_release entry )
    {
        for( u32 i = 0; i < queue_type_count; ++i )
        {
            entry.fences[ i ] = queues[ i ].release_point();
        }
        deferred.push_back( std::move( entry ) );
    }

    void device::impl::defer_release( com_ptr<IUnknown> object, D3D12MA::Allocation* allocation )
    {
        deferred_release entry;
        entry.object = std::move( object );
        entry.allocation = allocation;
        defer_release( std::move( entry ) );
    }

    void device::impl::process_deferred( bool force )
    {
        std::array<u64, queue_type_count> completed = {};
        for( u32 i = 0; i < queue_type_count; ++i )
        {
            completed[ i ] = queues[ i ].completed_value();
        }

        auto is_ready = [ & ]( const deferred_release& entry ) {
            if( force )
            {
                return true;
            }
            for( u32 i = 0; i < queue_type_count; ++i )
            {
                if( completed[ i ] < entry.fences[ i ] )
                {
                    return false;
                }
            }
            return true;
        };

        std::size_t kept = 0;
        for( std::size_t i = 0; i < deferred.size(); ++i )
        {
            deferred_release& entry = deferred[ i ];
            if( !is_ready( entry ) )
            {
                if( kept != i )
                {
                    deferred[ kept ] = std::move( entry );
                }
                ++kept;
                continue;
            }

            entry.object.reset();
            if( entry.allocation )
            {
                entry.allocation->Release();   // リソースへの参照を手放した後でメモリを返す
                entry.allocation = nullptr;
            }
            if( entry.dsv_descriptor != cpu_descriptor_heap::invalid_index )
            {
                dsv_heap.free( entry.dsv_descriptor );
            }
            if( entry.persistent_descriptor != shader_visible_heap::invalid_index )
            {
                shader_heap.free_persistent( entry.persistent_descriptor );
            }
            if( entry.rtv_descriptor != cpu_descriptor_heap::invalid_index )
            {
                rtv_heap.free( entry.rtv_descriptor );
            }
            if( entry.uav_descriptor != cpu_descriptor_heap::invalid_index )
            {
                uav_heap.free( entry.uav_descriptor );
            }
            if( entry.dsv_read_only_descriptor != cpu_descriptor_heap::invalid_index )
            {
                dsv_heap.free( entry.dsv_read_only_descriptor );
            }
            for( const u32 slice : entry.slice_dsv_descriptors )
            {
                if( slice != cpu_descriptor_heap::invalid_index )
                {
                    dsv_heap.free( slice );
                }
            }
            for( const u32 mip : entry.mip_uav_descriptors )
            {
                if( mip != cpu_descriptor_heap::invalid_index )
                {
                    uav_heap.free( mip );
                }
            }
        }
        deferred.resize( kept );
    }

    namespace
    {
        bool is_device_removed( HRESULT hr )
        {
            return hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET || hr == DXGI_ERROR_DEVICE_HUNG;
        }
    }

    bool device::impl::check( HRESULT hr, std::string_view what )
    {
        if( SUCCEEDED( hr ) )
        {
            return true;
        }
        if( is_device_removed( hr ) || ( d3d && FAILED( d3d->GetDeviceRemovedReason() ) ) )
        {
            lose( hr, what );
            return false;
        }
        std::scoped_lock lock( failures_mutex );
        if( reported_failures.insert( what ).second )
        {
            log_error( "{} に失敗しました (HRESULT 0x{:08X})", what, static_cast<unsigned long>( hr ) );
        }
        return false;
    }

    void device::impl::report( HRESULT hr, std::string_view what )
    {
        if( FAILED( hr ) )
        {
            lose( hr, what );
        }
    }

    void device::impl::lose( HRESULT hr, std::string_view what )
    {
        if( lost.exchange( true ) )   // 最初の 1 回だけ(後の呼び出しはすべて失敗する)
        {
            return;
        }
        const HRESULT reason = d3d ? d3d->GetDeviceRemovedReason() : S_OK;
        if( FAILED( reason ) )
        {
            log_error( "GPU デバイスが失われました: {} (HRESULT 0x{:08X}, 理由 0x{:08X})", what, static_cast<unsigned long>( hr ),
                       static_cast<unsigned long>( reason ) );
            if( desc.dred )
            {
                log_error( "DRED が有効です。デバッガで ID3D12DeviceRemovedExtendedData を確認してください" );
            }
        }
        else
        {
            log_error( "GPU を使い続けられません: {} に失敗しました (HRESULT 0x{:08X})", what, static_cast<unsigned long>( hr ) );
        }
    }

    bool device::lost() const noexcept
    {
        return m_impl->lost;
    }

    void* device::native_device() const noexcept
    {
        return m_impl->d3d.get();
    }

    device::device( std::unique_ptr<impl> device_impl ) : m_impl( std::move( device_impl ) ) {}

    device::~device() = default;

    result<std::unique_ptr<device>> device::create( const device_desc& desc )
    {
        auto impl_ptr = std::make_unique<impl>();
        if( auto r = impl_ptr->initialize( desc ); !r )
        {
            return r.error();
        }
        return std::unique_ptr<device>( new device( std::move( impl_ptr ) ) );
    }

    const device_caps& device::caps() const noexcept
    {
        return m_impl->caps;
    }

    u64 device::frame_number() const noexcept
    {
        return m_impl->frame_number;
    }

    driver_optimization_state device::set_driver_optimization( driver_optimization mode )
    {
        impl& d = *m_impl;
        if( !d.d3d6 )
        {
            return driver_optimization_state::unsupported;
        }
        const D3D12_BACKGROUND_PROCESSING_MODE processing = mode == driver_optimization::always ? D3D12_BACKGROUND_PROCESSING_MODE_ALLOW_INTRUSIVE_MEASUREMENTS
                                                                                                : D3D12_BACKGROUND_PROCESSING_MODE_ALLOWED;
        BOOL more = FALSE;
        if( !d.check( d.d3d6->SetBackgroundProcessingMode( processing, D3D12_MEASUREMENTS_ACTION_KEEP_ALL, nullptr, &more ),
                      "ID3D12Device6::SetBackgroundProcessingMode" ) )
        {
            return driver_optimization_state::unsupported;
        }
        return more ? driver_optimization_state::working : driver_optimization_state::finished;
    }

    void device::wait_idle()
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        NE_ASSERT( !m_impl->in_frame );
        for( queue& q : m_impl->queues )
        {
            q.wait( q.signal() );
        }
        m_impl->process_deferred( false );
    }

    command_context& device::begin_frame()
    {
        impl& d = *m_impl;
        std::unique_lock frame_lock( d.resource_mutex );   // end_frame() まで持つ
        NE_ASSERT( !d.in_frame );

        d.frame_index = static_cast<u32>( d.frame_number % frames_in_flight );

        // このフレーム番号を前回使ったフレームの GPU 完了を待つ
        d.graphics_queue().wait( d.frame_fences[ d.frame_index ] );
        d.collect_timers();   // 完了を待ったので、このフレーム番号を前回使ったフレームの結果が読める
        d.process_deferred( false );
        d.shader_heap.begin_frame( d.frame_index );
        d.constants.segment_begin = transient_constants::segment_size * d.frame_index;
        d.constants.used = 0;

        ID3D12CommandAllocator* allocator_ptr = d.command_allocators[ d.frame_index ].get();
        d.report( allocator_ptr->Reset(), "ID3D12CommandAllocator::Reset(graphics)" );
        ID3D12GraphicsCommandList* list = d.command_list.get();
        d.report( list->Reset( allocator_ptr, nullptr ), "ID3D12GraphicsCommandList::Reset(graphics)" );
        d.prepare_list( list, true );
        d.timers.frame_timer = d.begin_timer( list, false );

        d.compute_open = false;
        d.compute_last_signal = 0;
        d.graphics_waited_compute = 0;

        d.context_impl.list = list;
        d.context_impl.in_render_pass = false;
        d.context_impl.compute = false;
        d.context_impl.view_constants = 0;   // 前のフレームの領域は使わない
        d.compute_context_impl.view_constants = 0;
        d.graphics_queue().set_open_work( true );
        d.in_frame = true;
        d.frame_lock = std::move( frame_lock );
        return d.context;
    }

    void device::end_frame()
    {
        impl& d = *m_impl;
        NE_ASSERT( d.in_frame );
        NE_ASSERT( !d.context_impl.in_render_pass );   // end_render_pass() の呼び忘れ

        // compute キューに送っていないコマンドがあれば送り、graphics キューはその完了を待つ
        // (フレームのフェンスが compute の作業も含むようにする)
        if( d.compute_open )
        {
            d.execute_list( queue_type::compute );
            d.compute_last_signal = d.get_queue( queue_type::compute ).signal();
            d.compute_open = false;
        }
        if( d.compute_last_signal > d.graphics_waited_compute )
        {
            d.graphics_queue().wait_gpu( d.get_queue( queue_type::compute ), d.compute_last_signal );
            d.graphics_waited_compute = d.compute_last_signal;
        }

        d.end_timer( d.command_list.get(), d.timers.frame_timer );
        d.execute_list( queue_type::graphics );

        for( swap_chain::impl* target : d.present_list )
        {
            target->present();
        }

        const u64 fence = d.graphics_queue().signal();
        d.frame_fences[ d.frame_index ] = fence;
        d.previous_frame_fence = fence;
        for( swap_chain::impl* target : d.present_list )
        {
            target->last_used_fence = fence;
        }
        d.present_list.clear();

        d.context_impl.list = nullptr;
        ++d.frame_number;
        d.in_frame = false;
        d.frame_lock.unlock();   // begin_frame() で取ったもの
    }

    void device::impl::prepare_list( ID3D12GraphicsCommandList* list, bool graphics )
    {
        ID3D12DescriptorHeap* heaps[] = { shader_heap.native() };
        list->SetDescriptorHeaps( 1, heaps );
        list->SetComputeRootSignature( root_signature.get() );
        list->SetComputeRootDescriptorTable( root_parameter_srv_table, shader_heap.gpu( 0 ) );
        list->SetComputeRootDescriptorTable( root_parameter_uav_table, shader_heap.gpu( 0 ) );
        list->SetComputeRootDescriptorTable( root_parameter_texture_table, shader_heap.gpu( 0 ) );
        list->SetComputeRootDescriptorTable( root_parameter_texture_array_table, shader_heap.gpu( 0 ) );
        list->SetComputeRootDescriptorTable( root_parameter_texture_cube_table, shader_heap.gpu( 0 ) );
        list->SetComputeRootDescriptorTable( root_parameter_acceleration_structure_table, shader_heap.gpu( 0 ) );
        list->SetComputeRootDescriptorTable( root_parameter_texture_ms_table, shader_heap.gpu( 0 ) );
        if( graphics )
        {
            list->SetGraphicsRootSignature( root_signature.get() );
            list->SetGraphicsRootDescriptorTable( root_parameter_srv_table, shader_heap.gpu( 0 ) );
            list->SetGraphicsRootDescriptorTable( root_parameter_uav_table, shader_heap.gpu( 0 ) );
            list->SetGraphicsRootDescriptorTable( root_parameter_texture_table, shader_heap.gpu( 0 ) );
            list->SetGraphicsRootDescriptorTable( root_parameter_texture_array_table, shader_heap.gpu( 0 ) );
            list->SetGraphicsRootDescriptorTable( root_parameter_texture_cube_table, shader_heap.gpu( 0 ) );
            list->SetGraphicsRootDescriptorTable( root_parameter_acceleration_structure_table, shader_heap.gpu( 0 ) );
            list->SetGraphicsRootDescriptorTable( root_parameter_texture_ms_table, shader_heap.gpu( 0 ) );
        }
    }

    void device::impl::execute_list( queue_type type )
    {
        const bool graphics = type == queue_type::graphics;
        ID3D12GraphicsCommandList* list = graphics ? command_list.get() : compute_list.get();
        report( list->Close(), graphics ? "ID3D12GraphicsCommandList::Close(graphics)" : "ID3D12GraphicsCommandList::Close(compute)" );
        if( lost )   // 続けられない失敗の後は送らない(開けなかった・閉じられなかったリストを含む)
        {
            return;
        }
        // copy キューの転送が終わってから実行する
        u64& waited = graphics ? waited_copy_fence : compute_waited_copy_fence;
        if( pending_copy_fence > waited )
        {
            get_queue( type ).wait_gpu( get_queue( queue_type::copy ), pending_copy_fence );
            waited = pending_copy_fence;
        }
        ID3D12CommandList* lists[] = { list };
        get_queue( type ).execute( lists, 1 );
    }

    command_context& device::compute_context()
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        impl& d = *m_impl;
        NE_ASSERT( d.in_frame );
        if( !d.compute_open )
        {
            // 同じアロケータで、送信後に開き直したリストの続きとして記録する
            ID3D12CommandAllocator* allocator = d.compute_allocators[ d.frame_index ].get();
            if( d.compute_last_signal == 0 )
            {
                d.report( allocator->Reset(), "ID3D12CommandAllocator::Reset(compute)" );   // このフレームで初めて(前回の使用はフレームのフェンスで完了済み)
                // 前のフレームの graphics キューの作業が終わってから始める(前のフレームで graphics が使ったリソースを
                // このフレームの compute が同期なしに使い始めても、重ならないように)
                if( d.previous_frame_fence > 0 )
                {
                    d.get_queue( queue_type::compute ).wait_gpu( d.graphics_queue(), d.previous_frame_fence );
                }
            }
            d.report( d.compute_list->Reset( allocator, nullptr ), "ID3D12GraphicsCommandList::Reset(compute)" );
            d.prepare_list( d.compute_list.get(), false );
            d.compute_context_impl.list = d.compute_list.get();
            d.compute_context_impl.compute = true;
            d.compute_context_impl.bind_view_constants();   // 開き直したリストにも同じビューを置く
            d.compute_open = true;
            d.get_queue( queue_type::compute ).set_open_work( true );
        }
        return d.compute_context;
    }

    u64 device::submit( queue_type type )
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        impl& d = *m_impl;
        NE_ASSERT( d.in_frame );
        if( type == queue_type::compute )
        {
            if( !d.compute_open )
            {
                return d.compute_last_signal;
            }
            d.execute_list( queue_type::compute );
            d.compute_last_signal = d.get_queue( queue_type::compute ).signal();
            d.compute_open = false;
            return d.compute_last_signal;
        }
        NE_ASSERT( type == queue_type::graphics );
        NE_ASSERT( !d.context_impl.in_render_pass );
        d.execute_list( queue_type::graphics );
        const u64 value = d.graphics_queue().signal();
        // 同じアロケータのまま開き直して続きを記録する
        d.report( d.command_list->Reset( d.command_allocators[ d.frame_index ].get(), nullptr ), "ID3D12GraphicsCommandList::Reset(graphics)" );
        d.prepare_list( d.command_list.get(), true );
        d.context_impl.compute = false;
        d.context_impl.bind_view_constants();   // 開き直したリストにも同じビューを置く
        d.graphics_queue().set_open_work( true );
        return value;
    }

    void device::queue_wait( queue_type waiter, queue_type signaler, u64 value )
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        impl& d = *m_impl;
        if( waiter == queue_type::graphics && signaler == queue_type::compute )
        {
            if( value <= d.graphics_waited_compute )
            {
                return;
            }
            d.graphics_waited_compute = value;
        }
        d.get_queue( waiter ).wait_gpu( d.get_queue( signaler ), value );
    }

    result<std::unique_ptr<swap_chain>> device::create_swap_chain( const swap_chain_desc& desc )
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        auto impl_ptr = std::make_unique<swap_chain::impl>();
        if( auto r = impl_ptr->initialize( *m_impl, desc ); !r )
        {
            return r.error();
        }
        return std::make_unique<swap_chain>( std::move( impl_ptr ) );
    }
}
