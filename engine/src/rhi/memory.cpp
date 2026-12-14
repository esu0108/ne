// エイリアシング用の GPU メモリ(placed resource を置くヒープ)

#include "rhi/device_impl.h"

#include "ne/core/utf8.h"

#include <D3D12MemAlloc.h>

#include <string>
#include <string_view>

namespace ne::rhi
{
    result<memory_handle> device::create_memory( u64 size, memory_category category, std::string_view debug_name )
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        impl& d = *m_impl;
        if( size == 0 )
        {
            return make_error( "メモリのサイズが 0 です" );
        }
        D3D12MA::ALLOCATION_DESC allocation_desc = {};
        allocation_desc.HeapType = D3D12_HEAP_TYPE_DEFAULT;
        allocation_desc.Flags = D3D12MA::ALLOCATION_FLAG_COMMITTED;   // 専用のヒープ(大きく、作り直しも少ない)
        switch( category )
        {
        case memory_category::buffers: allocation_desc.ExtraHeapFlags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS; break;
        case memory_category::textures: allocation_desc.ExtraHeapFlags = D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES; break;
        case memory_category::render_targets: allocation_desc.ExtraHeapFlags = D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES; break;
        }
        D3D12_RESOURCE_ALLOCATION_INFO info = {};
        info.SizeInBytes = ( size + D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT - 1 ) &
                           ~u64( D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT - 1 );
        // 描く先のメモリには MSAA のテクスチャも置くので、ヒープを 4 MB に揃える(置く場所の揃え方はテクスチャの要件のとおり)
        info.Alignment = category == memory_category::render_targets ? D3D12_DEFAULT_MSAA_RESOURCE_PLACEMENT_ALIGNMENT
                                                                      : D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
        memory_entry entry;
        entry.size = info.SizeInBytes;
        entry.category = category;
        if( HRESULT hr = d.allocator->AllocateMemory( &allocation_desc, &info, &entry.allocation ); FAILED( hr ) )
        {
            return hresult_error( hr, "AllocateMemory" );
        }
        if( !debug_name.empty() )
        {
            entry.allocation->SetName( utf8_to_wide( debug_name ).c_str() );
        }
        const memory_handle handle = d.memories.create( std::move( entry ) );
        if( !handle )
        {
            d.defer_release( {}, entry.allocation );   // 入れられなかった(entry はそのまま)
            return make_error( "メモリの数が上限に達しました" );
        }
        return handle;
    }

    void device::destroy( memory_handle memory )
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        memory_entry* entry = m_impl->memories.get( memory );
        if( !entry )
        {
            NE_ASSERT_FAIL( "invalid handle" );
            return;
        }
        // 中に置いたリソースより後に返す(遅延解放は登録した順に処理する)
        m_impl->defer_release( {}, entry->allocation );
        m_impl->memories.destroy( memory );
    }
}
