#include "rhi/descriptor_heap.h"

#include "ne/core/log.h"

namespace ne::rhi
{
    // -------------------------------------------------------------------------
    // shader_visible_heap
    // -------------------------------------------------------------------------

    result<void> shader_visible_heap::initialize( ID3D12Device* device, u32 persistent_capacity, u32 ring_capacity,
                                                  u32 reserved_count )
    {
        NE_ASSERT( reserved_count <= persistent_capacity );

        D3D12_DESCRIPTOR_HEAP_DESC desc = {};
        desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        desc.NumDescriptors = persistent_capacity + ring_capacity;
        desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;

        if( HRESULT hr = device->CreateDescriptorHeap( &desc, IID_PPV_ARGS( m_heap.put() ) ); FAILED( hr ) )
        {
            return hresult_error( hr, "CreateDescriptorHeap(CBV_SRV_UAV)" );
        }
        set_debug_name( m_heap.get(), "ne.descriptor_heap.shader_visible" );

        m_cpu_start = m_heap->GetCPUDescriptorHandleForHeapStart();
        m_gpu_start = m_heap->GetGPUDescriptorHandleForHeapStart();
        m_descriptor_size = device->GetDescriptorHandleIncrementSize( D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV );

        m_persistent_capacity = persistent_capacity;
        m_persistent_next = reserved_count;

        m_ring_begin = persistent_capacity;
        m_ring_segment_size = ring_capacity / frames_in_flight;
        m_ring_segment_begin = m_ring_begin;
        m_ring_segment_used = 0;
        return {};
    }

    u32 shader_visible_heap::allocate_persistent()
    {
        if( !m_persistent_free.empty() )
        {
            const u32 index = m_persistent_free.back();
            m_persistent_free.pop_back();
            return index;
        }
        if( m_persistent_next >= m_persistent_capacity )
        {
            log_error( "常駐ディスクリプタが足りません (容量 {})", m_persistent_capacity );
            return invalid_index;
        }
        return m_persistent_next++;
    }

    void shader_visible_heap::free_persistent( u32 index )
    {
        NE_ASSERT( index < m_persistent_capacity );
        m_persistent_free.push_back( index );
    }

    void shader_visible_heap::begin_frame( u32 frame_index )
    {
        // このフレーム番号の区画は、前回使ったフレームの GPU 完了を device が待った後に再利用される
        m_ring_segment_begin = m_ring_begin + frame_index * m_ring_segment_size;
        m_ring_segment_used = 0;
    }

    u32 shader_visible_heap::allocate_transient( u32 count )
    {
        if( m_ring_segment_used + count > m_ring_segment_size )
        {
            log_error( "フレーム用ディスクリプタが足りません (区画の容量 {})", m_ring_segment_size );
            return invalid_index;
        }
        const u32 index = m_ring_segment_begin + m_ring_segment_used;
        m_ring_segment_used += count;
        return index;
    }

    // -------------------------------------------------------------------------
    // cpu_descriptor_heap
    // -------------------------------------------------------------------------

    result<void> cpu_descriptor_heap::initialize( ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type, u32 capacity,
                                                  std::string_view name )
    {
        D3D12_DESCRIPTOR_HEAP_DESC desc = {};
        desc.Type = type;
        desc.NumDescriptors = capacity;
        desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;

        if( HRESULT hr = device->CreateDescriptorHeap( &desc, IID_PPV_ARGS( m_heap.put() ) ); FAILED( hr ) )
        {
            return hresult_error( hr, "CreateDescriptorHeap" );
        }
        set_debug_name( m_heap.get(), name );

        m_cpu_start = m_heap->GetCPUDescriptorHandleForHeapStart();
        m_descriptor_size = device->GetDescriptorHandleIncrementSize( type );
        m_capacity = capacity;
        return {};
    }

    u32 cpu_descriptor_heap::allocate()
    {
        if( !m_free.empty() )
        {
            const u32 index = m_free.back();
            m_free.pop_back();
            return index;
        }
        if( m_next >= m_capacity )
        {
            log_error( "CPU ディスクリプタが足りません (容量 {})", m_capacity );
            return invalid_index;
        }
        return m_next++;
    }

    void cpu_descriptor_heap::free( u32 index )
    {
        NE_ASSERT( index < m_capacity );
        m_free.push_back( index );
    }
}
