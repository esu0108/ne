#pragma once

#include "rhi/d3d12_common.h"

#include <vector>

namespace ne::rhi
{
    // シェーダーから見える CBV/SRV/UAV ディスクリプタヒープ(全体で1つ)
    //
    // [0, persistent_capacity)      常駐領域: 寿命の長い SRV など(番号はリソースのエントリが持つ)
    // [persistent_capacity, 末尾)   リング領域: フレームごとの一時的なディスクリプタ。フレームごとに区画を分ける
    //
    // 常駐領域の先頭 reserved_count 個は予約済み(UAV テーブル用の null ディスクリプタなど)。
    class shader_visible_heap : non_copyable
    {
    public:
        static constexpr u32 invalid_index = 0xFFFFFFFFu;

        result<void> initialize( ID3D12Device* device, u32 persistent_capacity, u32 ring_capacity, u32 reserved_count );

        ID3D12DescriptorHeap* native() const noexcept { return m_heap.get(); }

        D3D12_CPU_DESCRIPTOR_HANDLE cpu( u32 index ) const noexcept
        {
            return { m_cpu_start.ptr + static_cast<SIZE_T>( index ) * m_descriptor_size };
        }
        D3D12_GPU_DESCRIPTOR_HANDLE gpu( u32 index ) const noexcept
        {
            return { m_gpu_start.ptr + static_cast<UINT64>( index ) * m_descriptor_size };
        }

        // 常駐領域から1つ確保する。解放は遅延破棄を通して free_persistent() で行う
        u32 allocate_persistent();
        void free_persistent( u32 index );

        // リング領域: begin_frame() でそのフレームの区画を空にし、allocate_transient() で確保する
        void begin_frame( u32 frame_index );
        u32 allocate_transient( u32 count );

    private:
        com_ptr<ID3D12DescriptorHeap> m_heap;
        D3D12_CPU_DESCRIPTOR_HANDLE m_cpu_start = {};
        D3D12_GPU_DESCRIPTOR_HANDLE m_gpu_start = {};
        u32 m_descriptor_size = 0;

        u32 m_persistent_capacity = 0;
        u32 m_persistent_next = 0;
        std::vector<u32> m_persistent_free;

        u32 m_ring_begin = 0;
        u32 m_ring_segment_size = 0;
        u32 m_ring_segment_begin = 0;
        u32 m_ring_segment_used = 0;
    };

    // シェーダーから見えない RTV / DSV / UAV(コピー元)用の小さなヒープ(固定サイズ、空きリスト管理)
    class cpu_descriptor_heap : non_copyable
    {
    public:
        static constexpr u32 invalid_index = 0xFFFFFFFFu;

        result<void> initialize( ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type, u32 capacity, std::string_view name );

        D3D12_CPU_DESCRIPTOR_HANDLE cpu( u32 index ) const noexcept
        {
            return { m_cpu_start.ptr + static_cast<SIZE_T>( index ) * m_descriptor_size };
        }

        u32 allocate();
        void free( u32 index );

    private:
        com_ptr<ID3D12DescriptorHeap> m_heap;
        D3D12_CPU_DESCRIPTOR_HANDLE m_cpu_start = {};
        u32 m_descriptor_size = 0;
        u32 m_capacity = 0;
        u32 m_next = 0;
        std::vector<u32> m_free;
    };
}
