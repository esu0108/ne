#include "rhi/queue.h"

#include "rhi/device_impl.h"

namespace ne::rhi
{
    namespace
    {
        D3D12_COMMAND_LIST_TYPE to_d3d12( queue_type type ) noexcept
        {
            switch( type )
            {
            case queue_type::graphics: return D3D12_COMMAND_LIST_TYPE_DIRECT;
            case queue_type::compute: return D3D12_COMMAND_LIST_TYPE_COMPUTE;
            case queue_type::copy: return D3D12_COMMAND_LIST_TYPE_COPY;
            }
            return D3D12_COMMAND_LIST_TYPE_DIRECT;
        }

        const char* name_of( queue_type type ) noexcept
        {
            switch( type )
            {
            case queue_type::graphics: return "graphics";
            case queue_type::compute: return "compute";
            case queue_type::copy: return "copy";
            }
            return "unknown";
        }
    }

    queue::~queue()
    {
        if( m_event )
        {
            CloseHandle( m_event );
        }
    }

    result<void> queue::initialize( device::impl& owner, ID3D12Device* device, queue_type kind )
    {
        m_owner = &owner;
        m_type = kind;

        D3D12_COMMAND_QUEUE_DESC desc = {};
        desc.Type = to_d3d12( kind );
        desc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
        desc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;

        if( HRESULT hr = device->CreateCommandQueue( &desc, IID_PPV_ARGS( m_queue.put() ) ); FAILED( hr ) )
        {
            return hresult_error( hr, "CreateCommandQueue" );
        }
        if( HRESULT hr = device->CreateFence( 0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS( m_fence.put() ) ); FAILED( hr ) )
        {
            return hresult_error( hr, "CreateFence" );
        }

        m_event = CreateEventW( nullptr, FALSE, FALSE, nullptr );
        if( !m_event )
        {
            return hresult_error( HRESULT_FROM_WIN32( GetLastError() ), "CreateEvent" );
        }

        const std::string name = std::format( "ne.queue.{}", name_of( kind ) );
        set_debug_name( m_queue.get(), name );
        set_debug_name( m_fence.get(), name + ".fence" );
        return {};
    }

    u64 queue::signal()
    {
        // 失敗しても値は進める(失敗すると lost になり、その値を待つ側は wait() が待たずに戻る)
        const u64 value = m_last_signaled + 1;
        m_owner->report( m_queue->Signal( m_fence.get(), value ), "ID3D12CommandQueue::Signal" );
        m_last_signaled = value;
        m_open_work = false;
        return value;
    }

    void queue::wait( u64 value )
    {
        if( value == 0 || m_owner->lost || is_completed( value ) )
        {
            return;
        }
        // イベントを付けられなければ待たない(待つとイベントが立たずに止まったままになる)
        m_owner->report( m_fence->SetEventOnCompletion( value, m_event ), "ID3D12Fence::SetEventOnCompletion" );
        if( m_owner->lost )
        {
            return;
        }
        if( WaitForSingleObject( m_event, INFINITE ) == WAIT_FAILED )
        {
            m_owner->report( HRESULT_FROM_WIN32( GetLastError() ), "WaitForSingleObject(フェンス)" );
        }
    }

    void queue::wait_gpu( const queue& other, u64 value )
    {
        if( value != 0 )
        {
            m_owner->report( m_queue->Wait( other.m_fence.get(), value ), "ID3D12CommandQueue::Wait" );
        }
    }

    u64 queue::completed_value() const noexcept
    {
        return m_fence ? m_fence->GetCompletedValue() : 0;
    }

    void queue::execute( ID3D12CommandList* const* lists, u32 count )
    {
        if( count > 0 )
        {
            m_queue->ExecuteCommandLists( count, lists );
        }
    }
}
