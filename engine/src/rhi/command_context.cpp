#include "rhi/swap_chain_impl.h"

#include <algorithm>
#include <optional>

namespace ne::rhi
{
    namespace
    {
        void transition( ID3D12GraphicsCommandList* list, ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
                         D3D12_RESOURCE_STATES after )
        {
            D3D12_RESOURCE_BARRIER barrier = {};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
            barrier.Transition.pResource = resource;
            barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            barrier.Transition.StateBefore = before;
            barrier.Transition.StateAfter = after;
            list->ResourceBarrier( 1, &barrier );
        }

        // レンダーパスの描く先(リソース、ビュー、大きさ)
        struct pass_target
        {
            ID3D12Resource* resource = nullptr;
            D3D12_CPU_DESCRIPTOR_HANDLE view = {};
            u32 width = 0;
            u32 height = 0;
            u32 array_size = 1;
        };

        // 描く先の大きさ(すべての描く先でそろえる)
        struct target_size
        {
            u32 width = 0;
            u32 height = 0;
            void use( u32 w, u32 h ) noexcept
            {
                NE_ASSERT( width == 0 || ( width == w && height == h ) );
                width = w;
                height = h;
            }
        };

        // 色の描く先: テクスチャか、スワップチェーンの今のバックバッファ(このフレームに表示する一覧に入れる)
        std::optional<pass_target> color_target( command_context::impl& c, const color_attachment& color )
        {
            device::impl& d = *c.owner;
            NE_ASSERT( !color.target.buffer() );
            if( swap_chain* back_buffer = color.target.back_buffer_of() )
            {
                swap_chain::impl& sc = back_buffer->internal();
                NE_ASSERT( sc.owner == c.owner );
                sc.wait_until_ready();
                const u32 index = sc.native->GetCurrentBackBufferIndex();
                if( std::find( d.present_list.begin(), d.present_list.end(), &sc ) == d.present_list.end() )
                {
                    d.present_list.push_back( &sc );
                }
                return pass_target{ .resource = sc.buffers[ index ].get(),
                                    .view = d.rtv_heap.cpu( color.raw_view ? sc.raw_rtvs[ index ] : sc.rtvs[ index ] ),
                                    .width = sc.width,
                                    .height = sc.height };
            }
            const texture_entry* entry = d.textures.get( color.target.texture() );
            if( !entry || entry->rtv == cpu_descriptor_heap::invalid_index )
            {
                NE_ASSERT_FAIL( "render_target のテクスチャではありません" );
                return std::nullopt;
            }
            return pass_target{ .resource = entry->resource.get(), .view = d.rtv_heap.cpu( entry->rtv ), .width = entry->width, .height = entry->height };
        }

        // 深度の描く先(読むだけのビューか、配列ならそのスライスのビュー)
        std::optional<pass_target> depth_target( command_context::impl& c, const depth_attachment& depth )
        {
            device::impl& d = *c.owner;
            const texture_entry* entry = d.textures.get( depth.texture );
            if( !entry || entry->dsv == cpu_descriptor_heap::invalid_index )
            {
                NE_ASSERT_FAIL( "depth_stencil のテクスチャではありません" );
                return std::nullopt;
            }
            u32 dsv_index = depth.read_only ? entry->dsv_read_only : entry->dsv;
            if( entry->array_size > 1 )
            {
                NE_ASSERT( depth.array_slice < entry->array_size && !depth.read_only );
                if( depth.array_slice > 0 )
                {
                    dsv_index = entry->slice_dsvs[ depth.array_slice ];
                }
            }
            return pass_target{ .resource = entry->resource.get(),
                                .view = d.dsv_heap.cpu( dsv_index ),
                                .width = entry->width,
                                .height = entry->height,
                                .array_size = entry->array_size };
        }

        void load_color( command_context::impl& c, const color_attachment& color, const pass_target& target )
        {
            if( color.load == load_op::clear )
            {
                c.list->ClearRenderTargetView( target.view, color.clear_color.data(), 0, nullptr );
            }
            else if( color.load == load_op::discard )
            {
                c.list->DiscardResource( target.resource, nullptr );
            }
        }

        void load_depth( command_context::impl& c, const depth_attachment& depth, const pass_target& target )
        {
            if( depth.read_only )
            {
                return;
            }
            if( depth.load == load_op::clear )
            {
                c.list->ClearDepthStencilView( target.view, D3D12_CLEAR_FLAG_DEPTH, depth.clear_depth, 0, 0, nullptr );
            }
            else if( depth.load == load_op::discard )
            {
                const D3D12_DISCARD_REGION region = { 0, nullptr, depth.array_slice, 1 };   // 配列ならそのスライスだけ
                c.list->DiscardResource( target.resource, target.array_size > 1 ? &region : nullptr );
            }
        }
    }

    // 描く先を選び(load_op どおりにクリアか discard)、ビューポートとシザーを描く先の全体にする
    void command_context::begin_render_pass( const render_pass_desc& desc )
    {
        impl& c = m_impl;
        NE_ASSERT( c.list != nullptr );
        NE_ASSERT( !c.in_render_pass );   // 前のパスの end_render_pass() の呼び忘れ
        NE_ASSERT( !c.compute_list );                            // compute キューではレンダーパスは使えない
        NE_ASSERT( desc.colors.size() <= max_color_attachments );

        std::array<D3D12_CPU_DESCRIPTOR_HANDLE, max_color_attachments> rtvs = {};
        target_size size;
        for( std::size_t i = 0; i < desc.colors.size(); ++i )
        {
            const std::optional<pass_target> target = color_target( c, desc.colors[ i ] );
            if( !target )
            {
                return;
            }
            rtvs[ i ] = target->view;
            size.use( target->width, target->height );
            load_color( c, desc.colors[ i ], *target );
        }
        std::optional<pass_target> depth;
        if( desc.depth.texture )
        {
            depth = depth_target( c, desc.depth );
            if( !depth )
            {
                return;
            }
            size.use( depth->width, depth->height );
            load_depth( c, desc.depth, *depth );
        }
        c.list->OMSetRenderTargets( static_cast<UINT>( desc.colors.size() ), desc.colors.empty() ? nullptr : rtvs.data(), FALSE,
                                    depth ? &depth->view : nullptr );

        const D3D12_VIEWPORT viewport = { 0.0f, 0.0f, static_cast<float>( size.width ), static_cast<float>( size.height ), 0.0f, 1.0f };
        const D3D12_RECT scissor = { 0, 0, static_cast<LONG>( size.width ), static_cast<LONG>( size.height ) };
        c.list->RSSetViewports( 1, &viewport );
        c.list->RSSetScissorRects( 1, &scissor );
        c.in_render_pass = true;
    }

    void command_context::set_viewport( const viewport& area )
    {
        impl& c = m_impl;
        NE_ASSERT( c.in_render_pass );
        const D3D12_VIEWPORT d3d = { static_cast<float>( area.x ), static_cast<float>( area.y ), static_cast<float>( area.width ),
                                     static_cast<float>( area.height ), 0.0f, 1.0f };
        const D3D12_RECT scissor = { static_cast<LONG>( area.x ), static_cast<LONG>( area.y ), static_cast<LONG>( area.x + area.width ),
                                     static_cast<LONG>( area.y + area.height ) };
        c.list->RSSetViewports( 1, &d3d );
        c.list->RSSetScissorRects( 1, &scissor );
    }

    void command_context::end_render_pass()
    {
        impl& c = m_impl;
        NE_ASSERT( c.in_render_pass );   // begin_render_pass() の呼び忘れ
        c.in_render_pass = false;        // バリアはレンダーグラフが入れる
    }

    void command_context::set_pipeline( pipeline_handle pipeline )
    {
        impl& c = m_impl;
        const pipeline_entry* entry = c.owner->pipelines.get( pipeline );
        if( !entry )
        {
            NE_ASSERT_FAIL( "invalid handle" );
            return;
        }
        NE_ASSERT( entry->compute || !c.compute_list );   // compute キューでは描画のパイプラインは使えない
        c.list->SetPipelineState( entry->pso.get() );
        c.compute = entry->compute;
        if( !entry->compute )
        {
            c.list->IASetPrimitiveTopology( entry->topology );
        }
    }

    void command_context::set_constants( std::span<const u32> values, u32 offset )
    {
        NE_ASSERT( offset + values.size() <= max_root_constants );
        if( m_impl.compute )
        {
            m_impl.list->SetComputeRoot32BitConstants( root_parameter_constants, static_cast<UINT>( values.size() ),
                                                       values.data(), offset );
        }
        else
        {
            m_impl.list->SetGraphicsRoot32BitConstants( root_parameter_constants, static_cast<UINT>( values.size() ),
                                                        values.data(), offset );
        }
    }

    void command_context::set_constant_buffer( std::span<const std::byte> data )
    {
        const D3D12_GPU_VIRTUAL_ADDRESS address = m_impl.owner->allocate_constants( data );
        if( address == 0 )
        {
            return;
        }
        if( m_impl.compute )
        {
            m_impl.list->SetComputeRootConstantBufferView( root_parameter_cbv, address );
        }
        else
        {
            m_impl.list->SetGraphicsRootConstantBufferView( root_parameter_cbv, address );
        }
    }

    void command_context::set_view_constants( frame_constants constants )
    {
        m_impl.view_constants = constants.address;
        m_impl.bind_view_constants();
    }

    void command_context::impl::bind_view_constants() const
    {
        if( view_constants == 0 || list == nullptr )
        {
            return;
        }
        list->SetComputeRootConstantBufferView( root_parameter_view, view_constants );
        if( !compute_list )
        {
            list->SetGraphicsRootConstantBufferView( root_parameter_view, view_constants );
        }
    }

    void command_context::set_index_buffer( buffer_handle buffer )
    {
        const buffer_entry* entry = m_impl.owner->buffers.get( buffer );
        if( !entry )
        {
            NE_ASSERT_FAIL( "invalid handle" );
            return;
        }
        NE_ASSERT( has_flag( entry->usage, buffer_usage::index ) );
        D3D12_INDEX_BUFFER_VIEW view = {};
        view.BufferLocation = entry->resource->GetGPUVirtualAddress();
        view.SizeInBytes = static_cast<UINT>( entry->size );
        view.Format = DXGI_FORMAT_R32_UINT;
        m_impl.list->IASetIndexBuffer( &view );
    }

    namespace
    {
        D3D12_RESOURCE_STATES to_d3d12( resource_state state ) noexcept
        {
            D3D12_RESOURCE_STATES out = D3D12_RESOURCE_STATE_COMMON;
            const auto add = [ & ]( resource_state flag, D3D12_RESOURCE_STATES value ) {
                if( has_flag( state, flag ) )
                {
                    out |= value;
                }
            };
            add( resource_state::copy_dest, D3D12_RESOURCE_STATE_COPY_DEST );
            add( resource_state::copy_source, D3D12_RESOURCE_STATE_COPY_SOURCE );
            add( resource_state::shader_resource,
                 D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE );
            add( resource_state::compute_shader_resource, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE );
            add( resource_state::index_buffer, D3D12_RESOURCE_STATE_INDEX_BUFFER );
            add( resource_state::unordered_access, D3D12_RESOURCE_STATE_UNORDERED_ACCESS );
            add( resource_state::indirect_argument, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT );
            add( resource_state::render_target, D3D12_RESOURCE_STATE_RENDER_TARGET );
            add( resource_state::depth_write, D3D12_RESOURCE_STATE_DEPTH_WRITE );
            add( resource_state::depth_read, D3D12_RESOURCE_STATE_DEPTH_READ );
            add( resource_state::resolve_source, D3D12_RESOURCE_STATE_RESOLVE_SOURCE );
            add( resource_state::resolve_dest, D3D12_RESOURCE_STATE_RESOLVE_DEST );
            return out;
        }

        ID3D12Resource* back_buffer_resource( swap_chain& target ) noexcept
        {
            swap_chain::impl& sc = target.internal();
            return sc.buffers[ sc.native->GetCurrentBackBufferIndex() ].get();
        }
    }

    void command_context::barriers( std::span<const resource_barrier> requests )
    {
        device::impl& d = *m_impl.owner;
        constexpr std::size_t batch_size = 32;
        std::array<D3D12_RESOURCE_BARRIER, batch_size> batch;
        UINT count = 0;

        const auto flush = [ & ] {
            if( count > 0 )
            {
                m_impl.list->ResourceBarrier( count, batch.data() );
                count = 0;
            }
        };

        for( const resource_barrier& request : requests )
        {
            ID3D12Resource* resource = request.resource.visit( [ & ]( const auto& target ) -> ID3D12Resource* {
                using type = std::decay_t<decltype( target )>;
                if constexpr( std::is_same_v<type, buffer_handle> )
                {
                    const buffer_entry* entry = d.buffers.get( target );
                    return entry ? entry->resource.get() : nullptr;
                }
                else if constexpr( std::is_same_v<type, texture_handle> )
                {
                    const texture_entry* entry = d.textures.get( target );
                    return entry ? entry->resource.get() : nullptr;
                }
                else if constexpr( std::is_same_v<type, swap_chain*> )
                {
                    return back_buffer_resource( *target );
                }
                else
                {
                    return nullptr;   // 空
                }
            } );
            if( !resource )
            {
                NE_ASSERT_FAIL( "invalid handle" );
                continue;
            }

            D3D12_RESOURCE_BARRIER& desc = batch[ count ];
            desc = {};
            switch( request.kind )
            {
            case resource_barrier::type::uav:
                desc.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
                desc.UAV.pResource = resource;
                break;
            case resource_barrier::type::aliasing:
                // 使い替える前のリソースは指定しない(同じメモリの、どのリソースからでも)
                desc.Type = D3D12_RESOURCE_BARRIER_TYPE_ALIASING;
                desc.Aliasing.pResourceBefore = nullptr;
                desc.Aliasing.pResourceAfter = resource;
                break;
            case resource_barrier::type::transition:
                if( request.before == request.after )
                {
                    continue;
                }
                desc.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                desc.Transition.pResource = resource;
                desc.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
                desc.Transition.StateBefore = to_d3d12( request.before );
                desc.Transition.StateAfter = to_d3d12( request.after );
                break;
            }
            if( ++count == batch_size )
            {
                flush();
            }
        }
        flush();
    }

    void command_context::barrier( buffer_handle buffer, resource_state before, resource_state after )
    {
        const buffer_entry* entry = m_impl.owner->buffers.get( buffer );
        if( !entry )
        {
            NE_ASSERT_FAIL( "invalid handle" );
            return;
        }
        if( before == after )
        {
            return;
        }
        transition( m_impl.list, entry->resource.get(), to_d3d12( before ), to_d3d12( after ) );
    }

    void command_context::uav_barrier( buffer_handle buffer )
    {
        const buffer_entry* entry = m_impl.owner->buffers.get( buffer );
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

    void command_context::discard( texture_handle texture )
    {
        const texture_entry* entry = m_impl.owner->textures.get( texture );
        if( !entry )
        {
            NE_ASSERT_FAIL( "invalid handle" );
            return;
        }
        m_impl.list->DiscardResource( entry->resource.get(), nullptr );
    }

    void command_context::resolve( texture_handle dst, texture_handle src )
    {
        const texture_entry* destination = m_impl.owner->textures.get( dst );
        const texture_entry* source = m_impl.owner->textures.get( src );
        if( !destination || !source )
        {
            NE_ASSERT_FAIL( "invalid handle" );
            return;
        }
        NE_ASSERT( source->sample_count > 1 && destination->sample_count == 1 && source->texture_format == destination->texture_format &&
                   source->width == destination->width && source->height == destination->height );
        m_impl.list->ResolveSubresource( destination->resource.get(), 0, source->resource.get(), 0, to_dxgi( source->texture_format ) );
    }

    void command_context::set_unordered_access( std::span<const buffer_handle> buffers )
    {
        std::array<unordered_access_view, uav_table_size> views = {};
        NE_ASSERT( buffers.size() <= uav_table_size );
        const std::size_t count = std::min<std::size_t>( buffers.size(), uav_table_size );
        for( std::size_t i = 0; i < count; ++i )
        {
            views[ i ] = unordered_access_view::of( buffers[ i ] );
        }
        set_unordered_access( std::span<const unordered_access_view>( views.data(), count ) );
    }

    void command_context::set_unordered_access( std::span<const unordered_access_view> views )
    {
        impl& c = m_impl;
        device::impl& d = *c.owner;
        NE_ASSERT( views.size() <= uav_table_size );

        // Resource Binding Tier 2 ではテーブルの全範囲が有効なディスクリプタである必要があるので、残りは null で埋める
        const u32 table = d.shader_heap.allocate_transient( uav_table_size );
        if( table == shader_visible_heap::invalid_index )
        {
            return;
        }
        for( u32 i = 0; i < uav_table_size; ++i )
        {
            u32 source = d.null_uav_descriptor;
            if( i < views.size() )
            {
                const unordered_access_view& view = views[ i ];
                u32 uav = cpu_descriptor_heap::invalid_index;
                NE_ASSERT( !view.resource.back_buffer_of() );   // バッファかテクスチャ
                if( const buffer_handle buffer = view.resource.buffer() )
                {
                    const buffer_entry* entry = d.buffers.get( buffer );
                    uav = entry ? entry->uav : cpu_descriptor_heap::invalid_index;
                }
                else if( const texture_handle texture = view.resource.texture() )
                {
                    const texture_entry* entry = d.textures.get( texture );
                    if( entry && view.mip < entry->mip_levels )
                    {
                        uav = view.mip == 0 ? entry->uav : entry->mip_uavs[ view.mip ];
                    }
                }
                if( view.resource )
                {
                    if( uav == cpu_descriptor_heap::invalid_index )
                    {
                        NE_ASSERT_FAIL( "unordered_access のリソースではありません" );
                    }
                    else
                    {
                        source = uav;
                    }
                }
            }
            d.d3d->CopyDescriptorsSimple( 1, d.shader_heap.cpu( table + i ), d.uav_heap.cpu( source ),
                                          D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV );
        }

        if( c.compute )
        {
            c.list->SetComputeRootDescriptorTable( root_parameter_uav_table, d.shader_heap.gpu( table ) );
        }
        else
        {
            c.list->SetGraphicsRootDescriptorTable( root_parameter_uav_table, d.shader_heap.gpu( table ) );
        }
    }

    void command_context::update_buffer( buffer_handle dst, u64 dst_offset, std::span<const std::byte> data )
    {
        const buffer_entry* entry = m_impl.owner->buffers.get( dst );
        if( !entry )
        {
            NE_ASSERT_FAIL( "invalid handle" );
            return;
        }
        NE_ASSERT( entry->memory == memory_type::gpu );
        NE_ASSERT( dst_offset + data.size() <= entry->size );
        if( data.empty() )
        {
            return;
        }

        const u64 source_offset = m_impl.owner->allocate_transient( data, 16 );
        if( source_offset == UINT64_MAX )
        {
            return;
        }
        m_impl.list->CopyBufferRegion( entry->resource.get(), dst_offset, m_impl.owner->constants.resource.get(),
                                       source_offset, data.size() );
    }

    void command_context::copy_buffer( buffer_handle dst, u64 dst_offset, buffer_handle src, u64 src_offset, u64 size )
    {
        const buffer_entry* destination = m_impl.owner->buffers.get( dst );
        const buffer_entry* source = m_impl.owner->buffers.get( src );
        if( !destination || !source )
        {
            NE_ASSERT_FAIL( "invalid handle" );
            return;
        }
        NE_ASSERT( destination->memory != memory_type::upload );
        NE_ASSERT( dst_offset + size <= destination->size && src_offset + size <= source->size );
        if( size == 0 )
        {
            return;
        }
        m_impl.list->CopyBufferRegion( destination->resource.get(), dst_offset, source->resource.get(), src_offset, size );
    }

    void command_context::draw( u32 vertex_count, u32 instance_count, u32 first_vertex, u32 first_instance )
    {
        m_impl.list->DrawInstanced( vertex_count, instance_count, first_vertex, first_instance );
    }

    void command_context::draw_indexed( u32 index_count, u32 instance_count, u32 first_index, u32 first_instance )
    {
        m_impl.list->DrawIndexedInstanced( index_count, instance_count, first_index, 0, first_instance );
    }

    void command_context::dispatch( u32 x, u32 y, u32 z )
    {
        NE_ASSERT( m_impl.compute );   // set_pipeline() でコンピュートパイプラインを設定しておく
        m_impl.list->Dispatch( x, y, z );
    }

    void command_context::execute_indirect( command_signature_handle signature, u32 max_count, buffer_handle arguments,
                                            u64 arguments_offset, buffer_handle count_buffer, u64 count_offset )
    {
        device::impl& d = *m_impl.owner;
        const command_signature_entry* signature_entry = d.command_signatures.get( signature );
        const buffer_entry* arguments_entry = d.buffers.get( arguments );
        if( !signature_entry || !arguments_entry )
        {
            NE_ASSERT_FAIL( "invalid handle" );
            return;
        }
        NE_ASSERT( arguments_offset + static_cast<u64>( max_count ) * signature_entry->stride <= arguments_entry->size );

        ID3D12Resource* count_resource = nullptr;
        if( count_buffer )
        {
            const buffer_entry* count_entry = d.buffers.get( count_buffer );
            if( !count_entry )
            {
                NE_ASSERT_FAIL( "invalid handle" );
                return;
            }
            count_resource = count_entry->resource.get();
        }
        if( max_count == 0 )
        {
            return;
        }
        m_impl.list->ExecuteIndirect( signature_entry->signature.get(), max_count, arguments_entry->resource.get(),
                                      arguments_offset, count_resource, count_offset );
    }

    gpu_timer command_context::begin_timer()
    {
        NE_ASSERT( m_impl.list != nullptr && !m_impl.in_render_pass );
        return m_impl.owner->begin_timer( m_impl.list, m_impl.compute_list );
    }

    void command_context::end_timer( gpu_timer timer )
    {
        NE_ASSERT( m_impl.list != nullptr && !m_impl.in_render_pass );
        m_impl.owner->end_timer( m_impl.list, timer );
    }
}
