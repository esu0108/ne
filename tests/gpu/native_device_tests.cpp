// rhi::device::native_device() を外部のライブラリのように使う(Windows・D3D12。GPU を使えなければ飛ばす):
// 描画スレッドがフレームを回している間に、別のスレッドが同じデバイスに自分のコンピュートキューを作って GPU の作業をする

#include "gpu_device.h"

#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <doctest/doctest.h>

#include <atomic>
#include <cstring>
#include <thread>

using namespace ne;

namespace
{
    using Microsoft::WRL::ComPtr;

    constexpr UINT64 buffer_size = 64 * 1024;

    ComPtr<ID3D12Resource> make_buffer( ID3D12Device& device, D3D12_HEAP_TYPE heap_type, D3D12_RESOURCE_STATES state )
    {
        D3D12_HEAP_PROPERTIES heap = {};
        heap.Type = heap_type;
        D3D12_RESOURCE_DESC desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = buffer_size;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> buffer;
        (void)device.CreateCommittedResource( &heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS( buffer.GetAddressOf() ) );
        return buffer;
    }

    // 自分のコンピュートキューでバッファをコピーして読み戻すのを rounds 回。すべて正しければ true
    bool run_external_work( ID3D12Device& device, u32 rounds )
    {
        D3D12_COMMAND_QUEUE_DESC queue_desc = {};
        queue_desc.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
        ComPtr<ID3D12CommandQueue> queue;
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList> list;
        ComPtr<ID3D12Fence> fence;
        if( FAILED( device.CreateCommandQueue( &queue_desc, IID_PPV_ARGS( queue.GetAddressOf() ) ) ) ||
            FAILED( device.CreateCommandAllocator( queue_desc.Type, IID_PPV_ARGS( allocator.GetAddressOf() ) ) ) ||
            FAILED( device.CreateCommandList( 0, queue_desc.Type, allocator.Get(), nullptr, IID_PPV_ARGS( list.GetAddressOf() ) ) ) ||
            FAILED( list->Close() ) || FAILED( device.CreateFence( 0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS( fence.GetAddressOf() ) ) ) )
        {
            return false;
        }
        const ComPtr<ID3D12Resource> source = make_buffer( device, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ );
        const ComPtr<ID3D12Resource> result = make_buffer( device, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST );
        void* written = nullptr;
        void* read = nullptr;
        if( !source || !result || FAILED( source->Map( 0, nullptr, &written ) ) || FAILED( result->Map( 0, nullptr, &read ) ) )
        {
            return false;
        }

        for( u32 round = 1; round <= rounds; ++round )
        {
            std::memset( written, static_cast<int>( round & 0xff ), buffer_size );
            if( FAILED( allocator->Reset() ) || FAILED( list->Reset( allocator.Get(), nullptr ) ) )
            {
                return false;
            }
            list->CopyBufferRegion( result.Get(), 0, source.Get(), 0, buffer_size );
            if( FAILED( list->Close() ) )
            {
                return false;
            }
            ID3D12CommandList* const lists[] = { list.Get() };
            queue->ExecuteCommandLists( 1, lists );
            // イベントが nullptr なら、GPU がその値に達するまで戻らない
            if( FAILED( queue->Signal( fence.Get(), round ) ) || FAILED( fence->SetEventOnCompletion( round, nullptr ) ) )
            {
                return false;
            }
            if( std::memcmp( read, written, buffer_size ) != 0 )
            {
                return false;
            }
        }
        return true;
    }
}

TEST_CASE( "rhi::device: native_device() に別のスレッドがコンピュートキューを作り、フレームと並行して使える" * doctest::test_suite( test::gpu_suite ) )
{
    rhi::device* device = test::gpu();
    REQUIRE( device != nullptr );   // 無ければ main が組ごと飛ばす
    auto* native = static_cast<ID3D12Device*>( device->native_device() );
    REQUIRE( native != nullptr );

    std::atomic<bool> working = true;
    std::atomic<bool> succeeded = false;
    std::thread external( [ & ] {
        succeeded = run_external_work( *native, 100 );
        working = false;
    } );
    do
    {
        (void)device->begin_frame();
        (void)device->compute_context();   // ne のコンピュートキューも同時に使う
        device->end_frame();
    } while( working.load() );
    external.join();
    device->wait_idle();
    CHECK( succeeded.load() );
    CHECK_FALSE( device->lost() );
}
