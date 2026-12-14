// レイトレーシングの加速構造(DXR 1.1 のインライン。ne/rhi/types.h の説明)

#include "rhi/device_impl.h"

#include "ne/core/log.h"

#include <D3D12MemAlloc.h>

#include <vector>

namespace ne::rhi
{
    namespace
    {
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS to_d3d12( acceleration_structure_flags flags ) noexcept
        {
            D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS out = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_NONE;
            if( has_flag( flags, acceleration_structure_flags::prefer_fast_trace ) )
            {
                out |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
            }
            if( has_flag( flags, acceleration_structure_flags::prefer_fast_build ) )
            {
                out |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
            }
            if( has_flag( flags, acceleration_structure_flags::allow_update ) )
            {
                out |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE;
            }
            return out;
        }

        D3D12_GPU_VIRTUAL_ADDRESS address_of( const device::impl& d, buffer_handle buffer, u64 offset ) noexcept
        {
            const buffer_entry* entry = d.buffers.get( buffer );
            return entry ? entry->resource->GetGPUVirtualAddress() + offset : 0;
        }

        // 三角形の組の定義(アドレスが引けないものは空の並びを返す)
        std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> geometry_descs( const device::impl& d, const blas_desc& desc )
        {
            std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> out;
            for( const blas_geometry& g : desc.geometries )
            {
                D3D12_RAYTRACING_GEOMETRY_DESC& e = out.emplace_back();
                e.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
                e.Flags = g.opaque ? D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE : D3D12_RAYTRACING_GEOMETRY_FLAG_NONE;
                e.Triangles.IndexFormat = DXGI_FORMAT_R32_UINT;
                e.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
                e.Triangles.IndexCount = g.index_count;
                e.Triangles.VertexCount = g.vertex_count;
                e.Triangles.IndexBuffer = address_of( d, g.indices, g.index_offset );
                e.Triangles.VertexBuffer.StartAddress = address_of( d, g.vertices, g.vertex_offset );
                e.Triangles.VertexBuffer.StrideInBytes = g.vertex_stride;
            }
            return out;
        }

        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS blas_inputs( const blas_desc& desc, std::span<const D3D12_RAYTRACING_GEOMETRY_DESC> geometries )
        {
            D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs = {};
            inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
            inputs.Flags = to_d3d12( desc.flags );
            inputs.NumDescs = static_cast<UINT>( geometries.size() );
            inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
            inputs.pGeometryDescs = geometries.data();
            return inputs;
        }

        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS tlas_inputs( u32 instance_count, acceleration_structure_flags flags, D3D12_GPU_VIRTUAL_ADDRESS instances )
        {
            D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs = {};
            inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
            inputs.Flags = to_d3d12( flags );
            inputs.NumDescs = instance_count;
            inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
            inputs.InstanceDescs = instances;
            return inputs;
        }

        acceleration_structure_sizes prebuild( const device::impl& d, const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& inputs )
        {
            if( !d.d3d5 || !d.caps.inline_raytracing() )
            {
                return {};
            }
            D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
            d.d3d5->GetRaytracingAccelerationStructurePrebuildInfo( &inputs, &info );
            return { .structure = info.ResultDataMaxSizeInBytes, .scratch = info.ScratchDataSizeInBytes, .update_scratch = info.UpdateScratchDataSizeInBytes };
        }

        // 作業用のバッファが使え、大きさが足りるか
        bool usable_scratch( const device::impl& d, buffer_handle scratch, u64 offset, u64 size ) noexcept
        {
            const buffer_entry* entry = d.buffers.get( scratch );
            return entry && has_flag( entry->usage, buffer_usage::unordered_access ) && offset % acceleration_structure_alignment == 0 &&
                   offset + size <= entry->size;
        }

        bool valid_geometry( const device::impl& d, const blas_geometry& g ) noexcept
        {
            const buffer_entry* vertices = d.buffers.get( g.vertices );
            const buffer_entry* indices = d.buffers.get( g.indices );
            return vertices && indices && g.vertex_count > 0 && g.index_count > 0 && g.index_count % 3 == 0 && g.vertex_stride >= 12 &&
                   g.vertex_stride % 4 == 0 && g.vertex_offset % 4 == 0 && g.index_offset % 4 == 0 &&
                   g.vertex_offset + u64{ g.vertex_count - 1 } * g.vertex_stride + 12 <= vertices->size && g.index_offset + u64{ g.index_count } * 4 <= indices->size;
        }

        // コマンドリストの DXR 版(ID3D12GraphicsCommandList4)
        com_ptr<ID3D12GraphicsCommandList4> raytracing_list( ID3D12GraphicsCommandList* list )
        {
            com_ptr<ID3D12GraphicsCommandList4> list4;
            if( list )
            {
                (void)list->QueryInterface( IID_PPV_ARGS( list4.put() ) );
            }
            return list4;
        }
    }

    // =========================================================================
    // device
    // =========================================================================

    acceleration_structure_sizes device::blas_sizes( const blas_desc& desc ) const
    {
        const std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> geometries = geometry_descs( *m_impl, desc );
        return prebuild( *m_impl, blas_inputs( desc, geometries ) );
    }

    acceleration_structure_sizes device::tlas_sizes( u32 instance_count, acceleration_structure_flags flags ) const
    {
        return prebuild( *m_impl, tlas_inputs( instance_count, flags, 0 ) );
    }

    result<acceleration_structure_handle> device::create_acceleration_structure( const acceleration_structure_desc& desc )
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        impl& d = *m_impl;
        if( !d.d3d5 || !d.caps.inline_raytracing() )
        {
            return make_error( "この GPU はレイトレーシング(DXR 1.1)に対応していません" );
        }
        if( desc.size == 0 )
        {
            return make_error( "加速構造の大きさが 0 です" );
        }
        acceleration_structure_entry entry;
        entry.kind = desc.kind;
        entry.size = ( desc.size + acceleration_structure_alignment - 1 ) / acceleration_structure_alignment * acceleration_structure_alignment;
        D3D12_RESOURCE_DESC resource_desc = {};
        resource_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        resource_desc.Width = entry.size;
        resource_desc.Height = 1;
        resource_desc.DepthOrArraySize = 1;
        resource_desc.MipLevels = 1;
        resource_desc.SampleDesc.Count = 1;
        resource_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        resource_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        D3D12MA::ALLOCATION_DESC allocation_desc = {};
        allocation_desc.HeapType = D3D12_HEAP_TYPE_DEFAULT;
        if( HRESULT hr = d.allocator->CreateResource( &allocation_desc, &resource_desc, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, nullptr,
                                                      &entry.allocation, IID_PPV_ARGS( entry.resource.put() ) );
            FAILED( hr ) )
        {
            return hresult_error( hr, "CreateResource(加速構造)" );
        }
        set_debug_name( entry.resource.get(), desc.debug_name );
        entry.address = entry.resource->GetGPUVirtualAddress();
        if( desc.kind == acceleration_structure_kind::top_level )
        {
            entry.srv = d.shader_heap.allocate_persistent();
            if( entry.srv == shader_visible_heap::invalid_index )
            {
                d.defer_release( release_of( entry ) );
                return make_error( "バインドレスのディスクリプタが足りません" );
            }
            D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
            srv.Format = DXGI_FORMAT_UNKNOWN;
            srv.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE;
            srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            srv.RaytracingAccelerationStructure.Location = entry.address;
            d.d3d->CreateShaderResourceView( nullptr, &srv, d.shader_heap.cpu( entry.srv ) );
        }
        const acceleration_structure_handle handle = d.acceleration_structures.create( std::move( entry ) );
        if( !handle )
        {
            d.defer_release( release_of( entry ) );   // 入れられなかった(entry はそのまま): 実体とディスクリプタを返す
            return make_error( "加速構造の数が上限に達しました" );
        }
        return handle;
    }

    void device::destroy( acceleration_structure_handle structure )
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        acceleration_structure_entry* entry = m_impl->acceleration_structures.get( structure );
        if( !entry )
        {
            NE_ASSERT_FAIL( "invalid handle" );
            return;
        }
        m_impl->defer_release( release_of( *entry ) );
        m_impl->acceleration_structures.destroy( structure );
    }

    u64 device::acceleration_structure_address( acceleration_structure_handle structure ) const noexcept
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        const acceleration_structure_entry* entry = m_impl->acceleration_structures.get( structure );
        return entry ? entry->address : 0;
    }

    u32 device::bindless_index( acceleration_structure_handle structure ) const noexcept
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        const acceleration_structure_entry* entry = m_impl->acceleration_structures.get( structure );
        return entry && entry->srv != shader_visible_heap::invalid_index ? entry->srv : invalid_bindless_index;
    }

    // =========================================================================
    // command_context
    // =========================================================================

    void command_context::uav_barrier( acceleration_structure_handle structure )
    {
        const acceleration_structure_entry* entry = m_impl.owner->acceleration_structures.get( structure );
        if( !entry )
        {
            NE_ASSERT_FAIL( "invalid handle" );
            return;
        }
        D3D12_RESOURCE_BARRIER desc = {};
        desc.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        desc.UAV.pResource = entry->resource.get();
        m_impl.list->ResourceBarrier( 1, &desc );
    }

    void command_context::build_blas( acceleration_structure_handle dst, const blas_desc& desc, buffer_handle scratch, u64 scratch_offset )
    {
        device::impl& d = *m_impl.owner;
        const acceleration_structure_entry* target = d.acceleration_structures.get( dst );
        if( !target || target->kind != acceleration_structure_kind::bottom_level || desc.geometries.empty() )
        {
            NE_ASSERT_FAIL( "build_blas: 加速構造が無効か BLAS でない、または三角形の組が空" );
            return;
        }
        for( const blas_geometry& g : desc.geometries )
        {
            if( !valid_geometry( d, g ) )
            {
                NE_ASSERT_FAIL( "build_blas: 三角形の組の頂点・インデックスが無効か範囲の外" );
                return;
            }
        }
        const std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> geometries = geometry_descs( d, desc );
        const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs = blas_inputs( desc, geometries );
        const acceleration_structure_sizes sizes = prebuild( d, inputs );
        if( sizes.structure > target->size || !usable_scratch( d, scratch, scratch_offset, sizes.scratch ) )
        {
            NE_ASSERT_FAIL( "build_blas: 加速構造か作業用のバッファが小さい(または作業用のバッファが unordered_access でない)" );
            return;
        }
        const com_ptr<ID3D12GraphicsCommandList4> list = raytracing_list( m_impl.list );
        if( !list )
        {
            NE_ASSERT_FAIL( "build_blas: コマンドリストが DXR に対応していない" );
            return;
        }
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build = {};
        build.DestAccelerationStructureData = target->address;
        build.ScratchAccelerationStructureData = address_of( d, scratch, scratch_offset );
        build.Inputs = inputs;
        list->BuildRaytracingAccelerationStructure( &build, 0, nullptr );
    }

    void command_context::update_blas( acceleration_structure_handle dst, const blas_desc& desc, buffer_handle scratch, u64 scratch_offset )
    {
        device::impl& d = *m_impl.owner;
        const acceleration_structure_entry* target = d.acceleration_structures.get( dst );
        if( !target || target->kind != acceleration_structure_kind::bottom_level || desc.geometries.empty() ||
            !has_flag( desc.flags, acceleration_structure_flags::allow_update ) )
        {
            NE_ASSERT_FAIL( "update_blas: 加速構造が無効か BLAS でない、三角形の組が空、または allow_update でない" );
            return;
        }
        for( const blas_geometry& g : desc.geometries )
        {
            if( !valid_geometry( d, g ) )
            {
                NE_ASSERT_FAIL( "update_blas: 三角形の組の頂点・インデックスが無効か範囲の外" );
                return;
            }
        }
        const std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> geometries = geometry_descs( d, desc );
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs = blas_inputs( desc, geometries );
        const acceleration_structure_sizes sizes = prebuild( d, inputs );
        if( !usable_scratch( d, scratch, scratch_offset, sizes.update_scratch ) )
        {
            NE_ASSERT_FAIL( "update_blas: 作業用のバッファが小さい(または unordered_access でない)" );
            return;
        }
        const com_ptr<ID3D12GraphicsCommandList4> list = raytracing_list( m_impl.list );
        if( !list )
        {
            NE_ASSERT_FAIL( "update_blas: コマンドリストが DXR に対応していない" );
            return;
        }
        inputs.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE;
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build = {};
        build.DestAccelerationStructureData = target->address;
        build.SourceAccelerationStructureData = target->address;   // その場で合わせ直す
        build.ScratchAccelerationStructureData = address_of( d, scratch, scratch_offset );
        build.Inputs = inputs;
        list->BuildRaytracingAccelerationStructure( &build, 0, nullptr );
    }

    void command_context::build_tlas( acceleration_structure_handle dst, buffer_handle instances, u64 instance_offset, u32 instance_count,
                                      buffer_handle scratch, u64 scratch_offset, acceleration_structure_flags flags )
    {
        device::impl& d = *m_impl.owner;
        const acceleration_structure_entry* target = d.acceleration_structures.get( dst );
        const buffer_entry* instance_buffer = d.buffers.get( instances );
        if( !target || target->kind != acceleration_structure_kind::top_level || !instance_buffer ||
            instance_offset % raytracing_instance_alignment != 0 || instance_offset + u64{ instance_count } * sizeof( raytracing_instance ) > instance_buffer->size )
        {
            NE_ASSERT_FAIL( "build_tlas: 加速構造が無効か TLAS でない、またはインスタンスの並びが範囲の外" );
            return;
        }
        const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs =
            tlas_inputs( instance_count, flags, instance_buffer->resource->GetGPUVirtualAddress() + instance_offset );
        const acceleration_structure_sizes sizes = prebuild( d, inputs );
        if( sizes.structure > target->size || !usable_scratch( d, scratch, scratch_offset, sizes.scratch ) )
        {
            NE_ASSERT_FAIL( "build_tlas: 加速構造か作業用のバッファが小さい(または作業用のバッファが unordered_access でない)" );
            return;
        }
        const com_ptr<ID3D12GraphicsCommandList4> list = raytracing_list( m_impl.list );
        if( !list )
        {
            NE_ASSERT_FAIL( "build_tlas: コマンドリストが DXR に対応していない" );
            return;
        }
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build = {};
        build.DestAccelerationStructureData = target->address;
        build.ScratchAccelerationStructureData = address_of( d, scratch, scratch_offset );
        build.Inputs = inputs;
        list->BuildRaytracingAccelerationStructure( &build, 0, nullptr );
    }
}
