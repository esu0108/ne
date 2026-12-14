// copy キューでの転送(バッファとテクスチャの初期データ)と、フレームごとの一時領域・定数

#include "rhi/device_impl.h"

#include "ne/core/log.h"

#include <D3D12MemAlloc.h>

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace ne::rhi
{
    result<void> device::impl::upload_buffer( ID3D12Resource* dst, u64 dst_offset, std::span<const std::byte> data )
    {
        if( data.empty() )
        {
            return {};
        }

        // 転送元(UPLOAD ヒープ)
        D3D12MA::ALLOCATION_DESC allocation_desc = {};
        allocation_desc.HeapType = D3D12_HEAP_TYPE_UPLOAD;
        const D3D12_RESOURCE_DESC staging_desc = make_buffer_desc( data.size(), D3D12_RESOURCE_FLAG_NONE );

        com_ptr<ID3D12Resource> staging;
        D3D12MA::Allocation* staging_allocation = nullptr;
        if( HRESULT hr = allocator->CreateResource( &allocation_desc, &staging_desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                    &staging_allocation, IID_PPV_ARGS( staging.put() ) );
            FAILED( hr ) )
        {
            return hresult_error( hr, "CreateResource(転送元)" );
        }
        set_debug_name( staging.get(), "ne.upload_staging" );

        void* mapped = nullptr;
        const D3D12_RANGE no_read = { 0, 0 };
        if( HRESULT hr = staging->Map( 0, &no_read, &mapped ); FAILED( hr ) )
        {
            staging.reset();
            staging_allocation->Release();
            return hresult_error( hr, "Map(転送元)" );
        }
        std::memcpy( mapped, data.data(), data.size() );
        staging->Unmap( 0, nullptr );

        return submit_copy( staging.get(), staging_allocation, [ & ]( ID3D12GraphicsCommandList* list, ID3D12Resource* source ) {
            // 転送先は COMMON 状態で作ってあり、copy キュー上で COPY_DEST へ暗黙に遷移する
            list->CopyBufferRegion( dst, dst_offset, source, 0, data.size() );
        } );
    }

    template <class F>
    result<void> device::impl::submit_copy( ID3D12Resource* staging, D3D12MA::Allocation* staging_allocation, F&& record )
    {
        // 完了済みのアロケータを再利用する(無ければ増やす)
        queue& copy_queue = get_queue( queue_type::copy );
        upload_batch* batch = nullptr;
        for( upload_batch& candidate : upload_batches )
        {
            if( copy_queue.is_completed( candidate.fence ) )
            {
                batch = &candidate;
                break;
            }
        }
        if( !batch )
        {
            upload_batch created;
            if( HRESULT hr = d3d->CreateCommandAllocator( D3D12_COMMAND_LIST_TYPE_COPY, IID_PPV_ARGS( created.allocator.put() ) );
                FAILED( hr ) )
            {
                defer_release( com_ptr<IUnknown>( staging ), staging_allocation );
                return hresult_error( hr, "CreateCommandAllocator(COPY)" );
            }
            upload_batches.push_back( std::move( created ) );
            batch = &upload_batches.back();
        }

        if( !check( batch->allocator->Reset(), "ID3D12CommandAllocator::Reset(copy)" ) ||
            !check( copy_list->Reset( batch->allocator.get(), nullptr ), "ID3D12GraphicsCommandList::Reset(copy)" ) )
        {
            defer_release( com_ptr<IUnknown>( staging ), staging_allocation );
            return make_error( "転送のコマンドリストを開けません" );
        }
        record( copy_list.get(), staging );
        if( !check( copy_list->Close(), "ID3D12GraphicsCommandList::Close(copy)" ) )
        {
            defer_release( com_ptr<IUnknown>( staging ), staging_allocation );
            return make_error( "転送のコマンドリストを閉じられません" );
        }

        ID3D12CommandList* lists[] = { copy_list.get() };
        copy_queue.execute( lists, 1 );
        batch->fence = copy_queue.signal();
        pending_copy_fence = batch->fence;

        // 転送元は copy キューの完了後に解放する
        defer_release( com_ptr<IUnknown>( staging ), staging_allocation );
        return {};
    }

    result<void> device::impl::upload_texture( ID3D12Resource* dst, const D3D12_RESOURCE_DESC& resource_desc,
                                               std::span<const texture_subresource_data> data )
    {
        const u32 count = static_cast<u32>( data.size() );
        std::array<D3D12_PLACED_SUBRESOURCE_FOOTPRINT, max_texture_mip_levels * max_texture_array_size> layouts = {};
        std::array<UINT, max_texture_mip_levels * max_texture_array_size> rows = {};
        std::array<UINT64, max_texture_mip_levels * max_texture_array_size> row_sizes = {};
        if( count == 0 || count > layouts.size() )
        {
            return make_error( "テクスチャの初期データの数が不正です" );
        }
        UINT64 total = 0;
        d3d->GetCopyableFootprints( &resource_desc, 0, count, 0, layouts.data(), rows.data(), row_sizes.data(), &total );
        for( u32 i = 0; i < count; ++i )
        {
            if( data[ i ].rows != rows[ i ] || data[ i ].row_pitch < row_sizes[ i ] ||
                data[ i ].data.size() < static_cast<u64>( data[ i ].row_pitch ) * data[ i ].rows )
            {
                return make_error( std::format( "テクスチャの初期データの大きさが合いません(サブリソース {})", i ) );
            }
        }

        D3D12MA::ALLOCATION_DESC allocation_desc = {};
        allocation_desc.HeapType = D3D12_HEAP_TYPE_UPLOAD;
        const D3D12_RESOURCE_DESC staging_desc = make_buffer_desc( total, D3D12_RESOURCE_FLAG_NONE );
        com_ptr<ID3D12Resource> staging;
        D3D12MA::Allocation* staging_allocation = nullptr;
        if( HRESULT hr = allocator->CreateResource( &allocation_desc, &staging_desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                    &staging_allocation, IID_PPV_ARGS( staging.put() ) );
            FAILED( hr ) )
        {
            return hresult_error( hr, "CreateResource(テクスチャの転送元)" );
        }
        set_debug_name( staging.get(), "ne.upload_staging.texture" );
        void* mapped = nullptr;
        const D3D12_RANGE no_read = { 0, 0 };
        if( HRESULT hr = staging->Map( 0, &no_read, &mapped ); FAILED( hr ) )
        {
            staging.reset();
            staging_allocation->Release();
            return hresult_error( hr, "Map(テクスチャの転送元)" );
        }
        // GPU の行の揃え(256 バイト)に合わせて詰め直す
        for( u32 i = 0; i < count; ++i )
        {
            std::byte* base = static_cast<std::byte*>( mapped ) + layouts[ i ].Offset;
            for( u32 row = 0; row < rows[ i ]; ++row )
            {
                std::memcpy( base + static_cast<u64>( row ) * layouts[ i ].Footprint.RowPitch,
                             data[ i ].data.data() + static_cast<u64>( row ) * data[ i ].row_pitch,
                             static_cast<std::size_t>( row_sizes[ i ] ) );
            }
        }
        staging->Unmap( 0, nullptr );

        return submit_copy( staging.get(), staging_allocation, [ & ]( ID3D12GraphicsCommandList* list, ID3D12Resource* source ) {
            for( u32 i = 0; i < count; ++i )
            {
                D3D12_TEXTURE_COPY_LOCATION to = {};
                to.pResource = dst;
                to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                to.SubresourceIndex = i;
                D3D12_TEXTURE_COPY_LOCATION from = {};
                from.pResource = source;
                from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                from.PlacedFootprint = layouts[ i ];
                list->CopyTextureRegion( &to, 0, 0, 0, &from, nullptr );
            }
        } );
    }

    u64 device::impl::allocate_transient( std::span<const std::byte> data, u64 alignment )
    {
        const u64 start = ( constants.used + alignment - 1 ) / alignment * alignment;
        if( start + data.size() > transient_constants::segment_size )
        {
            log_error( "フレームの一時領域が足りません ({} バイト)", transient_constants::segment_size );
            return UINT64_MAX;
        }
        const u64 offset = constants.segment_begin + start;
        std::memcpy( constants.mapped + offset, data.data(), data.size() );
        constants.used = start + data.size();
        return offset;
    }

    frame_constants device::upload_constants( std::span<const std::byte> data )
    {
        NE_ASSERT( m_impl->in_frame );
        const D3D12_GPU_VIRTUAL_ADDRESS address = m_impl->allocate_constants( data );
        return { .address = address, .size = address != 0 ? static_cast<u32>( data.size() ) : 0u };
    }

    D3D12_GPU_VIRTUAL_ADDRESS device::impl::allocate_constants( std::span<const std::byte> data )
    {
        const u64 offset = allocate_transient( data, transient_constants::alignment );
        return offset == UINT64_MAX ? 0 : constants.gpu_address + offset;
    }
}
