// rhi::device(D3D12)のパイプライン(グラフィックス・コンピュート)と ExecuteIndirect の command signature

#include "rhi/device_impl.h"

#include <algorithm>
#include <span>

namespace ne::rhi
{
    namespace
    {
        // ExecuteIndirect の1コマンドの並び
        struct indirect_layout
        {
            std::vector<D3D12_INDIRECT_ARGUMENT_DESC> arguments;
            u32 packed_size = 0;                // 詰めたときのバイト数
            bool needs_root_signature = false;  // ルート定数を書く
        };

        // 引数を D3D12 の定義にする。draw / draw_indexed / dispatch は最後に1つだけ
        result<indirect_layout> translate_indirect_arguments( std::span<const indirect_argument> arguments )
        {
            if( arguments.empty() )
            {
                return make_error( "ExecuteIndirect の引数が指定されていません" );
            }
            indirect_layout layout;
            layout.arguments.reserve( arguments.size() );
            bool has_action = false;
            for( const indirect_argument& argument : arguments )
            {
                if( has_action )
                {
                    return make_error( "draw / draw_indexed / dispatch は引数の最後に1つだけ置けます" );
                }
                D3D12_INDIRECT_ARGUMENT_DESC d3d_argument = {};
                switch( argument.type )
                {
                case indirect_argument_type::draw:
                    d3d_argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW;
                    layout.packed_size += sizeof( indirect_draw );
                    has_action = true;
                    break;
                case indirect_argument_type::draw_indexed:
                    d3d_argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;
                    layout.packed_size += sizeof( indirect_draw_indexed );
                    has_action = true;
                    break;
                case indirect_argument_type::dispatch:
                    d3d_argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH;
                    layout.packed_size += sizeof( indirect_dispatch );
                    has_action = true;
                    break;
                case indirect_argument_type::index_buffer:
                    d3d_argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_INDEX_BUFFER_VIEW;
                    layout.packed_size += sizeof( indirect_index_buffer_view );
                    break;
                case indirect_argument_type::constants:
                    if( argument.constant_count == 0 || argument.constant_offset + argument.constant_count > command_context::max_root_constants )
                    {
                        return make_error( "ExecuteIndirect のルート定数の範囲が不正です" );
                    }
                    d3d_argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT;
                    d3d_argument.Constant.RootParameterIndex = root_parameter_constants;
                    d3d_argument.Constant.DestOffsetIn32BitValues = argument.constant_offset;
                    d3d_argument.Constant.Num32BitValuesToSet = argument.constant_count;
                    layout.packed_size += 4 * argument.constant_count;
                    layout.needs_root_signature = true;
                    break;
                }
                layout.arguments.push_back( d3d_argument );
            }
            if( !has_action )
            {
                return make_error( "ExecuteIndirect の引数の最後には draw / draw_indexed / dispatch が必要です" );
            }
            return layout;
        }

        D3D12_CULL_MODE to_d3d12( cull_mode value ) noexcept
        {
            switch( value )
            {
            case cull_mode::none: return D3D12_CULL_MODE_NONE;
            case cull_mode::front: return D3D12_CULL_MODE_FRONT;
            case cull_mode::back: return D3D12_CULL_MODE_BACK;
            }
            return D3D12_CULL_MODE_BACK;
        }

        D3D12_PRIMITIVE_TOPOLOGY_TYPE to_topology_type( primitive_topology value ) noexcept
        {
            switch( value )
            {
            case primitive_topology::triangle_list:
            case primitive_topology::triangle_strip: return D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            case primitive_topology::line_list: return D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
            case primitive_topology::point_list: return D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT;
            }
            return D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        }

        D3D12_PRIMITIVE_TOPOLOGY to_topology( primitive_topology value ) noexcept
        {
            switch( value )
            {
            case primitive_topology::triangle_list: return D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
            case primitive_topology::triangle_strip: return D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
            case primitive_topology::line_list: return D3D_PRIMITIVE_TOPOLOGY_LINELIST;
            case primitive_topology::point_list: return D3D_PRIMITIVE_TOPOLOGY_POINTLIST;
            }
            return D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
        }

        D3D12_BLEND_DESC to_blend_state( blend_mode blend ) noexcept
        {
            const D3D12_BLEND destination = blend == blend_mode::premultiplied_alpha ? D3D12_BLEND_INV_SRC_ALPHA
                                            : blend == blend_mode::additive || blend == blend_mode::max ? D3D12_BLEND_ONE
                                                                                                         : D3D12_BLEND_ZERO;
            const D3D12_BLEND_OP op = blend == blend_mode::max ? D3D12_BLEND_OP_MAX : D3D12_BLEND_OP_ADD;   // MAX は係数を使わない(ONE にする)
            D3D12_BLEND_DESC state = {};
            for( D3D12_RENDER_TARGET_BLEND_DESC& rt : state.RenderTarget )
            {
                rt.BlendEnable = blend == blend_mode::none ? FALSE : TRUE;
                rt.LogicOpEnable = FALSE;
                rt.SrcBlend = D3D12_BLEND_ONE;
                rt.DestBlend = destination;
                rt.BlendOp = op;
                rt.SrcBlendAlpha = D3D12_BLEND_ONE;
                rt.DestBlendAlpha = destination;
                rt.BlendOpAlpha = op;
                rt.LogicOp = D3D12_LOGIC_OP_NOOP;
                rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
            }
            return state;
        }

        D3D12_RASTERIZER_DESC to_rasterizer_state( const graphics_pipeline_desc& desc ) noexcept
        {
            return {
                .FillMode = D3D12_FILL_MODE_SOLID,
                .CullMode = to_d3d12( desc.cull ),
                .FrontCounterClockwise = TRUE,   // 右手系・反時計回りが表(glTF と同じ)
                .DepthBias = desc.depth_bias,
                .DepthBiasClamp = desc.depth_bias_clamp,
                .SlopeScaledDepthBias = desc.slope_scaled_depth_bias,
                .DepthClipEnable = desc.depth_clip ? TRUE : FALSE,
                .MultisampleEnable = desc.sample_count > 1 ? TRUE : FALSE,   // 線の描き方にだけ効く(三角形はいつも見本ごと)
                .AntialiasedLineEnable = FALSE,
                .ForcedSampleCount = 0,
                .ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF,
            };
        }

        D3D12_DEPTH_STENCIL_DESC to_depth_stencil_state( const graphics_pipeline_desc& desc ) noexcept
        {
            D3D12_DEPTH_STENCIL_DESC state = {};
            state.DepthEnable = desc.depth_test ? TRUE : FALSE;
            state.DepthWriteMask = desc.depth_write ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
            switch( desc.depth_compare )
            {
            case compare_op::always: state.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS; break;
            case compare_op::equal: state.DepthFunc = D3D12_COMPARISON_FUNC_EQUAL; break;
            case compare_op::greater_equal: state.DepthFunc = D3D12_COMPARISON_FUNC_GREATER_EQUAL; break;   // reversed-Z
            }
            state.StencilEnable = FALSE;
            return state;
        }

        // レンダーターゲットの形式は先頭から詰めて並べる。その数
        result<u32> count_render_targets( const graphics_pipeline_desc& desc )
        {
            const auto first_unused = std::ranges::find( desc.render_target_formats, format::unknown );
            if( std::any_of( first_unused, desc.render_target_formats.end(), []( format f ) { return f != format::unknown; } ) )
            {
                return make_error( "レンダーターゲットの形式は先頭から詰めて指定してください" );
            }
            return static_cast<u32>( first_unused - desc.render_target_formats.begin() );
        }
    }

    result<pipeline_handle> device::create_graphics_pipeline( const graphics_pipeline_desc& desc )
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        if( desc.vertex_shader.empty() )
        {
            return make_error( "頂点シェーダーが指定されていません" );
        }
        const result<u32> render_target_count = count_render_targets( desc );
        if( !render_target_count )
        {
            return render_target_count.error();
        }

        D3D12_GRAPHICS_PIPELINE_STATE_DESC pso = {};
        pso.pRootSignature = m_impl->root_signature.get();
        pso.VS = { desc.vertex_shader.data(), desc.vertex_shader.size() };
        if( !desc.pixel_shader.empty() )
        {
            pso.PS = { desc.pixel_shader.data(), desc.pixel_shader.size() };
        }
        pso.BlendState = to_blend_state( desc.blend );
        pso.SampleMask = UINT_MAX;
        pso.RasterizerState = to_rasterizer_state( desc );
        pso.DepthStencilState = to_depth_stencil_state( desc );
        pso.PrimitiveTopologyType = to_topology_type( desc.topology );
        pso.NumRenderTargets = *render_target_count;
        for( u32 i = 0; i < *render_target_count; ++i )
        {
            pso.RTVFormats[ i ] = to_dxgi( desc.render_target_formats[ i ] );
        }
        pso.DSVFormat = to_dxgi( desc.depth_format );
        if( !is_valid_sample_count( desc.sample_count ) )
        {
            return make_error( "グラフィックスパイプラインの sample_count は 1 / 2 / 4 / 8 にしてください" );
        }
        pso.SampleDesc = { desc.sample_count, 0 };

        pipeline_entry entry;
        entry.topology = to_topology( desc.topology );
        if( HRESULT hr = m_impl->d3d->CreateGraphicsPipelineState( &pso, IID_PPV_ARGS( entry.pso.put() ) ); FAILED( hr ) )
        {
            return hresult_error( hr, "CreateGraphicsPipelineState" );
        }
        set_debug_name( entry.pso.get(), desc.debug_name );

        const pipeline_handle handle_value = m_impl->pipelines.create( std::move( entry ) );
        if( !handle_value )
        {
            return make_error( "パイプラインの数が上限に達しました" );
        }
        return handle_value;
    }

    result<pipeline_handle> device::create_compute_pipeline( const compute_pipeline_desc& desc )
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        if( desc.compute_shader.empty() )
        {
            return make_error( "コンピュートシェーダーが指定されていません" );
        }

        D3D12_COMPUTE_PIPELINE_STATE_DESC pso = {};
        pso.pRootSignature = m_impl->root_signature.get();
        pso.CS = { desc.compute_shader.data(), desc.compute_shader.size() };

        pipeline_entry entry;
        entry.compute = true;
        if( HRESULT hr = m_impl->d3d->CreateComputePipelineState( &pso, IID_PPV_ARGS( entry.pso.put() ) ); FAILED( hr ) )
        {
            return hresult_error( hr, "CreateComputePipelineState" );
        }
        set_debug_name( entry.pso.get(), desc.debug_name );

        const pipeline_handle handle_value = m_impl->pipelines.create( std::move( entry ) );
        if( !handle_value )
        {
            return make_error( "パイプラインの数が上限に達しました" );
        }
        return handle_value;
    }

    result<command_signature_handle> device::create_command_signature( const command_signature_desc& desc )
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        auto layout = translate_indirect_arguments( desc.arguments );
        if( !layout )
        {
            return layout.error();
        }
        const u32 stride = desc.stride != 0 ? desc.stride : layout->packed_size;
        if( stride < layout->packed_size || stride % 4 != 0 )
        {
            return make_error( "ExecuteIndirect の1コマンドのバイト数が不正です" );
        }

        D3D12_COMMAND_SIGNATURE_DESC signature_desc = {};
        signature_desc.ByteStride = stride;
        signature_desc.NumArgumentDescs = static_cast<UINT>( layout->arguments.size() );
        signature_desc.pArgumentDescs = layout->arguments.data();

        command_signature_entry entry;
        entry.stride = stride;
        if( HRESULT hr = m_impl->d3d->CreateCommandSignature(
                &signature_desc, layout->needs_root_signature ? m_impl->root_signature.get() : nullptr,
                IID_PPV_ARGS( entry.signature.put() ) );
            FAILED( hr ) )
        {
            return hresult_error( hr, "CreateCommandSignature" );
        }
        set_debug_name( entry.signature.get(), desc.debug_name );

        const command_signature_handle handle_value = m_impl->command_signatures.create( std::move( entry ) );
        if( !handle_value )
        {
            return make_error( "コマンドシグネチャの数が上限に達しました" );
        }
        return handle_value;
    }

    void device::destroy( command_signature_handle signature )
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        command_signature_entry* entry = m_impl->command_signatures.get( signature );
        if( !entry )
        {
            NE_ASSERT_FAIL( "invalid handle" );
            return;
        }
        com_ptr<IUnknown> object;
        entry->signature.as( object );
        m_impl->defer_release( std::move( object ) );
        m_impl->command_signatures.destroy( signature );
    }

    void device::destroy( pipeline_handle pipeline )
    {
        const std::scoped_lock lock( m_impl->resource_mutex );
        pipeline_entry* entry = m_impl->pipelines.get( pipeline );
        if( !entry )
        {
            NE_ASSERT_FAIL( "invalid handle" );
            return;
        }
        com_ptr<IUnknown> object;
        entry->pso.as( object );
        m_impl->defer_release( std::move( object ) );
        m_impl->pipelines.destroy( pipeline );
    }
}
