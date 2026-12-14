// バッファの作成・ビュー・破棄、マップ、メモリの要件

#include "rhi/device_impl.h"

#include "ne/core/log.h"

#include <D3D12MemAlloc.h>

#include <cstddef>
#include <cstring>
#include <format>
#include <string_view>

namespace ne::rhi
{
    namespace
    {
        result<void> validate_buffer( const buffer_desc& desc, std::span<const std::byte> initial_data )
        {
            if( desc.size == 0 )
            {
                return make_error( "バッファのサイズが 0 です" );
            }
            if( ( has_flag( desc.usage, buffer_usage::shader_resource ) || has_flag( desc.usage, buffer_usage::unordered_access ) ) &&
                desc.size % 4 != 0 )
            {
                return make_error( "shader_resource / unordered_access のバッファのサイズは 4 の倍数にしてください" );
            }
            if( has_flag( desc.usage, buffer_usage::unordered_access ) && desc.memory != memory_type::gpu )
            {
                return make_error( "unordered_access のバッファは memory_type::gpu にしてください" );
            }
            if( initial_data.size() > desc.size )
            {
                return make_error( "初期データがバッファより大きいです" );
            }
            if( desc.memory == memory_type::readback && ( desc.usage != buffer_usage::none || !initial_data.empty() || desc.placement ) )
            {
                return make_error( "readback のバッファは usage を none にし、初期データと置く場所を指定しないでください" );
            }
            return {};
        }

        // バッファのリソースを作る(desc.placement があればそのメモリに重ねて置く)
        result<void> allocate_buffer( device::impl& d, const buffer_desc& desc, buffer_entry& entry )
        {
            const bool upload = desc.memory == memory_type::upload;
            const bool readback = desc.memory == memory_type::readback;
            const D3D12_RESOURCE_FLAGS flags = has_flag( desc.usage, buffer_usage::unordered_access )
                                                   ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS
                                                   : D3D12_RESOURCE_FLAG_NONE;
            const D3D12_RESOURCE_DESC resource_desc = make_buffer_desc( desc.size, flags );
            // GPU 専用のバッファは COMMON で作る(バッファはアクセス時に暗黙に状態が遷移する)。readback はずっと COPY_DEST
            const D3D12_RESOURCE_STATES initial_state = upload     ? D3D12_RESOURCE_STATE_GENERIC_READ
                                                        : readback ? D3D12_RESOURCE_STATE_COPY_DEST
                                                                   : D3D12_RESOURCE_STATE_COMMON;
            if( desc.placement )
            {
                const memory_entry* memory = d.memories.get( desc.placement );
                if( !memory || memory->category != memory_category::buffers || upload || readback )
                {
                    return make_error( "バッファを置くメモリが無効か、区分が違います" );
                }
                if( HRESULT hr = d.allocator->CreateAliasingResource( memory->allocation, desc.placement_offset, &resource_desc,
                                                                      initial_state, nullptr, IID_PPV_ARGS( entry.resource.put() ) );
                    FAILED( hr ) )
                {
                    return hresult_error( hr, "CreateAliasingResource(バッファ)" );
                }
                return {};
            }
            D3D12MA::ALLOCATION_DESC allocation_desc = {};
            allocation_desc.HeapType = upload ? D3D12_HEAP_TYPE_UPLOAD : readback ? D3D12_HEAP_TYPE_READBACK : D3D12_HEAP_TYPE_DEFAULT;
            if( HRESULT hr = d.allocator->CreateResource( &allocation_desc, &resource_desc, initial_state, nullptr, &entry.allocation,
                                                          IID_PPV_ARGS( entry.resource.put() ) );
                FAILED( hr ) )
            {
                return hresult_error( hr, "CreateResource(バッファ)" );
            }
            return {};
        }

        // CPU から書くバッファと読み戻すバッファは開いたままにする。初期データを書く(送る)
        result<void> write_initial_data( device::impl& d, const buffer_desc& desc, buffer_entry& entry, std::span<const std::byte> initial_data )
        {
            if( desc.memory == memory_type::readback )
            {
                void* mapped = nullptr;
                if( HRESULT hr = entry.resource->Map( 0, nullptr, &mapped ); FAILED( hr ) )   // 全体を読む
                {
                    return hresult_error( hr, "Map(readback のバッファ)" );
                }
                entry.mapped = static_cast<std::byte*>( mapped );
                return {};
            }
            if( desc.memory == memory_type::upload )
            {
                void* mapped = nullptr;
                const D3D12_RANGE no_read = { 0, 0 };
                if( HRESULT hr = entry.resource->Map( 0, &no_read, &mapped ); FAILED( hr ) )
                {
                    return hresult_error( hr, "Map(バッファ)" );
                }
                entry.mapped = static_cast<std::byte*>( mapped );
                if( !initial_data.empty() )
                {
                    std::memcpy( entry.mapped, initial_data.data(), initial_data.size() );
                }
                return {};
            }
            if( !initial_data.empty() )
            {
                return d.upload_buffer( entry.resource.get(), 0, initial_data );
            }
            return {};
        }

        // バインドレス: 常駐領域に ByteAddressBuffer の SRV を置く。
        // UAV: シェーダーから見えないヒープに RWByteAddressBuffer のディスクリプタを置き、使うときにコピーする
        result<void> create_buffer_views( device::impl& d, const buffer_desc& desc, buffer_entry& entry )
        {
            const UINT elements = static_cast<UINT>( desc.size / 4 );
            if( has_flag( desc.usage, buffer_usage::shader_resource ) )
            {
                entry.srv = d.shader_heap.allocate_persistent();
                if( entry.srv == shader_visible_heap::invalid_index )
                {
                    return make_error( "バインドレスのディスクリプタが足りません" );
                }
                D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
                srv.Format = DXGI_FORMAT_R32_TYPELESS;
                srv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
                srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                srv.Buffer.NumElements = elements;
                srv.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
                d.d3d->CreateShaderResourceView( entry.resource.get(), &srv, d.shader_heap.cpu( entry.srv ) );
            }
            if( has_flag( desc.usage, buffer_usage::unordered_access ) )
            {
                entry.uav = d.uav_heap.allocate();
                if( entry.uav == cpu_descriptor_heap::invalid_index )
                {
                    return make_error( "UAV ディスクリプタが足りません" );
                }
                D3D12_UNORDERED_ACCESS_VIEW_DESC uav = {};
                uav.Format = DXGI_FORMAT_R32_TYPELESS;
                uav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
                uav.Buffer.NumElements = elements;
                uav.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
                d.d3d->CreateUnorderedAccessView( entry.resource.get(), nullptr, &uav, d.uav_heap.cpu( entry.uav ) );
            }
            return {};
        }

        // 初期データを書き、使い方に合わせたビューを作る
        result<void> initialize_buffer( device::impl& d, const buffer_desc& desc, buffer_entry& entry, std::span<const std::byte> initial_data )
        {
            if( auto r = write_initial_data( d, desc, entry, initial_data ); !r )
            {
                return r;
            }
            return create_buffer_views( d, desc, entry );
        }
    }

    result<buffer_handle> device::create_buffer( const buffer_desc& desc, std::span<const std::byte> initial_data )
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        impl& d = *m_impl;
        if( auto valid = validate_buffer( desc, initial_data ); !valid )
        {
            return valid.error();
        }
        buffer_entry entry;
        entry.size = desc.size;
        entry.usage = desc.usage;
        entry.memory = desc.memory;
        if( auto r = allocate_buffer( d, desc, entry ); !r )
        {
            return r.error();
        }
        set_debug_name( entry.resource.get(), desc.debug_name );
        if( auto r = initialize_buffer( d, desc, entry, initial_data ); !r )
        {
            // 作りかけのリソースとディスクリプタは、GPU が使い終わってから解放する
            d.defer_release( release_of( entry ) );
            return r.error();
        }
        const buffer_handle handle = d.buffers.create( std::move( entry ) );
        if( !handle )
        {
            d.defer_release( release_of( entry ) );   // 入れられなかった(entry はそのまま): 実体とディスクリプタを返す
            return make_error( "バッファの数が上限に達しました" );
        }
        return handle;
    }

    void device::destroy( buffer_handle buffer )
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        buffer_entry* entry = m_impl->buffers.get( buffer );
        if( !entry )
        {
            NE_ASSERT_FAIL( "invalid handle" );
            return;
        }
        m_impl->defer_release( release_of( *entry ) );
        m_impl->buffers.destroy( buffer );
    }

    u32 device::bindless_index( buffer_handle buffer ) const noexcept
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        const buffer_entry* entry = m_impl->buffers.get( buffer );
        return entry ? entry->srv : invalid_bindless_index;
    }

    indirect_index_buffer_view device::index_buffer_view( buffer_handle buffer ) const noexcept
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        static_assert( sizeof( indirect_index_buffer_view ) == sizeof( D3D12_INDEX_BUFFER_VIEW ) );
        static_assert( std::is_trivially_copyable_v<D3D12_INDEX_BUFFER_VIEW> );

        const buffer_entry* entry = m_impl->buffers.get( buffer );
        if( !entry || !has_flag( entry->usage, buffer_usage::index ) )
        {
            NE_ASSERT_FAIL( "index のバッファではありません" );
            return {};
        }
        D3D12_INDEX_BUFFER_VIEW view = {};
        view.BufferLocation = entry->resource->GetGPUVirtualAddress();
        view.SizeInBytes = static_cast<UINT>( entry->size );
        view.Format = DXGI_FORMAT_R32_UINT;
        return std::bit_cast<indirect_index_buffer_view>( view );
    }

    std::byte* device::mapped_data( buffer_handle buffer ) const noexcept
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        const buffer_entry* entry = m_impl->buffers.get( buffer );
        return entry ? entry->mapped : nullptr;
    }

    memory_requirements device::buffer_memory_requirements( const buffer_desc& desc ) const
    {
        const D3D12_RESOURCE_FLAGS flags = has_flag( desc.usage, buffer_usage::unordered_access )
                                               ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS
                                               : D3D12_RESOURCE_FLAG_NONE;
        const D3D12_RESOURCE_DESC resource_desc = make_buffer_desc( desc.size, flags );
        const D3D12_RESOURCE_ALLOCATION_INFO info = allocation_info( m_impl->d3d.get(), resource_desc );
        return { info.SizeInBytes, info.Alignment, memory_category::buffers };
    }
}
