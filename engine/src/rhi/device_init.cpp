// rhi::device(D3D12)の初期化: デバッグレイヤー → アダプター → 機能の確認 → キュー → アロケーター → ディスクリプタヒープ
// → ルートシグネチャ → コマンドリスト → 定数バッファ

#include "rhi/device_impl.h"

#include "ne/core/log.h"

#include <D3D12MemAlloc.h>

#include <array>
#include <cfloat>
#include <format>
#include <span>
#include <string>
#include <type_traits>

namespace ne::rhi
{
    namespace
    {
        const char* severity_name( D3D12_MESSAGE_SEVERITY severity ) noexcept
        {
            switch( severity )
            {
            case D3D12_MESSAGE_SEVERITY_CORRUPTION: return "CORRUPTION";
            case D3D12_MESSAGE_SEVERITY_ERROR: return "ERROR";
            case D3D12_MESSAGE_SEVERITY_WARNING: return "WARNING";
            case D3D12_MESSAGE_SEVERITY_INFO: return "INFO";
            case D3D12_MESSAGE_SEVERITY_MESSAGE: return "MESSAGE";
            }
            return "UNKNOWN";
        }

        // デバッグレイヤーのメッセージをエンジンのログに流す
        void CALLBACK on_debug_message( D3D12_MESSAGE_CATEGORY, D3D12_MESSAGE_SEVERITY severity, D3D12_MESSAGE_ID id,
                                        LPCSTR description, void* )
        {
            log_level level = log_level::info;
            if( severity <= D3D12_MESSAGE_SEVERITY_ERROR )
            {
                level = log_level::error;
            }
            else if( severity == D3D12_MESSAGE_SEVERITY_WARNING )
            {
                level = log_level::warning;
            }
            log( level, "[D3D12 {} #{}] {}", severity_name( severity ), static_cast<int>( id ), description );
        }

        D3D12_STATIC_SAMPLER_DESC make_static_sampler( u32 shader_register, D3D12_FILTER filter,
                                                       D3D12_TEXTURE_ADDRESS_MODE address,
                                                       D3D12_COMPARISON_FUNC comparison = D3D12_COMPARISON_FUNC_NEVER )
        {
            D3D12_STATIC_SAMPLER_DESC desc = {};
            desc.Filter = filter;
            desc.AddressU = address;
            desc.AddressV = address;
            desc.AddressW = address;
            desc.MipLODBias = 0.0f;
            desc.MaxAnisotropy = filter == D3D12_FILTER_ANISOTROPIC ? 16 : 1;
            desc.ComparisonFunc = comparison;
            desc.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_BLACK;
            desc.MinLOD = 0.0f;
            desc.MaxLOD = D3D12_FLOAT32_MAX;
            desc.ShaderRegister = shader_register;
            desc.RegisterSpace = 0;
            desc.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
            return desc;
        }

        // ルートシグネチャのバインドの並び(1.0 と 1.1 で同じ。1.1 だけ定義子を volatile にする):
        //   定数(b0)、CBV(b1)、ビューの CBV(b2)、SRV のテーブル(space1。境界なし)、UAV のテーブル(space0)、
        //   Texture2D / Texture2DArray / TextureCube のテーブル(space2 / space3 / space4。SRV テーブルと同じヒープの先頭を指す)、
        //   加速構造(space5)、Texture2DMS(space6)
        template <class Range, class Parameter>
        HRESULT serialize_root_signature( std::span<const D3D12_STATIC_SAMPLER_DESC> samplers, ID3DBlob** blob, ID3DBlob** error_blob )
        {
            constexpr bool version_1_1 = std::is_same_v<Parameter, D3D12_ROOT_PARAMETER1>;
            const auto range = []( D3D12_DESCRIPTOR_RANGE_TYPE type, UINT count, UINT space ) {
                Range r = {};
                r.RangeType = type;
                r.NumDescriptors = count;
                r.RegisterSpace = space;
                if constexpr( version_1_1 )
                {
                    r.Flags = D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE | D3D12_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE;
                }
                return r;
            };
            const Range srv_range = range( D3D12_DESCRIPTOR_RANGE_TYPE_SRV, UINT_MAX, 1 );
            const Range uav_range = range( D3D12_DESCRIPTOR_RANGE_TYPE_UAV, command_context::uav_table_size, 0 );
            const Range texture_range = range( D3D12_DESCRIPTOR_RANGE_TYPE_SRV, UINT_MAX, 2 );
            const Range texture_array_range = range( D3D12_DESCRIPTOR_RANGE_TYPE_SRV, UINT_MAX, 3 );
            const Range texture_cube_range = range( D3D12_DESCRIPTOR_RANGE_TYPE_SRV, UINT_MAX, 4 );
            const Range acceleration_structure_range = range( D3D12_DESCRIPTOR_RANGE_TYPE_SRV, UINT_MAX, 5 );
            const Range texture_ms_range = range( D3D12_DESCRIPTOR_RANGE_TYPE_SRV, UINT_MAX, 6 );

            Parameter params[ root_parameter_count ] = {};
            params[ root_parameter_constants ].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            params[ root_parameter_constants ].Constants = { 0, 0, command_context::max_root_constants };
            params[ root_parameter_cbv ].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
            params[ root_parameter_cbv ].Descriptor.ShaderRegister = 1;
            params[ root_parameter_view ].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
            params[ root_parameter_view ].Descriptor.ShaderRegister = 2;
            const auto table = [ & ]( u32 index, const Range& r ) {
                params[ index ].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
                params[ index ].DescriptorTable = { 1, &r };
            };
            table( root_parameter_srv_table, srv_range );
            table( root_parameter_uav_table, uav_range );
            table( root_parameter_texture_table, texture_range );
            table( root_parameter_texture_array_table, texture_array_range );
            table( root_parameter_texture_cube_table, texture_cube_range );
            table( root_parameter_acceleration_structure_table, acceleration_structure_range );
            table( root_parameter_texture_ms_table, texture_ms_range );
            for( Parameter& p : params )
            {
                p.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
            }

            D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc = {};
            const auto fill = [ & ]( auto& d ) {
                d.NumParameters = root_parameter_count;
                d.pParameters = params;
                d.NumStaticSamplers = static_cast<UINT>( samplers.size() );
                d.pStaticSamplers = samplers.data();
                d.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;
            };
            if constexpr( version_1_1 )
            {
                desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
                fill( desc.Desc_1_1 );
            }
            else
            {
                desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_0;
                fill( desc.Desc_1_0 );
            }
            return D3D12SerializeVersionedRootSignature( &desc, blob, error_blob );
        }
    }

    result<void> device::impl::initialize( const device_desc& device_desc_value )
    {
        desc = device_desc_value;
        // 順に作る(どれかが失敗したら、そこで止めてエラーを返す。作れた分はデストラクタが片付ける)
        using step = result<void> ( impl::* )();
        constexpr step steps[] = {
            &impl::enable_debug_layers,
            &impl::create_factory_and_adapter,
            &impl::configure_debug_messages,
            &impl::query_caps,
            &impl::create_queues,
            &impl::create_allocator,
            &impl::create_descriptor_heaps,
            &impl::create_root_signature,
            &impl::create_command_lists,
            &impl::create_constant_buffers,
        };
        for( const step s : steps )
        {
            if( auto r = ( this->*s )(); !r )
            {
                return r;
            }
        }
        return {};
    }

    // デバッグレイヤーと DRED(デバイス作成より前に設定する)
    result<void> device::impl::enable_debug_layers()
    {
        if( desc.debug_layer )
        {
            com_ptr<ID3D12Debug1> debug;
            if( SUCCEEDED( D3D12GetDebugInterface( IID_PPV_ARGS( debug.put() ) ) ) )
            {
                debug->EnableDebugLayer();
                if( desc.gpu_based_validation )
                {
                    debug->SetEnableGPUBasedValidation( TRUE );
                }
                log_info( "D3D12 デバッグレイヤーを有効にしました (GPU-based validation: {})",
                          desc.gpu_based_validation ? "ON" : "OFF" );
            }
            else
            {
                log_warning( "D3D12 デバッグレイヤーを取得できませんでした" );
            }
        }

        if( desc.dred )
        {
            com_ptr<ID3D12DeviceRemovedExtendedDataSettings> dred;
            if( SUCCEEDED( D3D12GetDebugInterface( IID_PPV_ARGS( dred.put() ) ) ) )
            {
                dred->SetAutoBreadcrumbsEnablement( D3D12_DRED_ENABLEMENT_FORCED_ON );
                dred->SetPageFaultEnablement( D3D12_DRED_ENABLEMENT_FORCED_ON );
            }
        }
        return {};
    }

    // DXGI ファクトリと、Feature Level 12_0 のデバイスを作れる最初のハードウェアのアダプタ
    result<void> device::impl::create_factory_and_adapter()
    {
        const UINT factory_flags = desc.debug_layer ? DXGI_CREATE_FACTORY_DEBUG : 0;
        if( HRESULT hr = CreateDXGIFactory2( factory_flags, IID_PPV_ARGS( factory.put() ) ); FAILED( hr ) )
        {
            return hresult_error( hr, "CreateDXGIFactory2" );
        }

        for( UINT i = 0;; ++i )
        {
            com_ptr<IDXGIAdapter1> candidate;
            if( factory->EnumAdapterByGpuPreference( i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                                     IID_PPV_ARGS( candidate.put() ) ) == DXGI_ERROR_NOT_FOUND )
            {
                break;
            }

            DXGI_ADAPTER_DESC1 adapter_desc = {};
            candidate->GetDesc1( &adapter_desc );
            if( adapter_desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE )
            {
                continue;
            }

            com_ptr<ID3D12Device> created;
            if( SUCCEEDED( D3D12CreateDevice( candidate.get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS( created.put() ) ) ) )
            {
                adapter = std::move( candidate );
                d3d = std::move( created );
                caps.adapter_name = wide_to_utf8( adapter_desc.Description );
                caps.dedicated_video_memory = adapter_desc.DedicatedVideoMemory;
                break;
            }
        }

        if( !d3d )
        {
            return make_error( "Feature Level 12_0 に対応した GPU が見つかりません" );
        }
        set_debug_name( d3d.get(), "ne.device" );
        (void)d3d.as( d3d16 );
        (void)d3d.as( d3d6 );
        return {};
    }

    // デバッグレイヤーのメッセージ(デバッガーで止める、ログへ流す)
    result<void> device::impl::configure_debug_messages()
    {
        if( desc.debug_layer )
        {
            com_ptr<ID3D12InfoQueue> queue_base;
            if( SUCCEEDED( d3d.as( queue_base ) ) && IsDebuggerPresent() )
            {
                queue_base->SetBreakOnSeverity( D3D12_MESSAGE_SEVERITY_CORRUPTION, TRUE );
                queue_base->SetBreakOnSeverity( D3D12_MESSAGE_SEVERITY_ERROR, TRUE );
            }
            if( SUCCEEDED( d3d.as( info_queue ) ) )
            {
                info_queue->RegisterMessageCallback( on_debug_message, D3D12_MESSAGE_CALLBACK_FLAG_NONE, nullptr,
                                                     &info_queue_cookie );
            }
        }
        return {};
    }

    // 機能の判定と、最小構成の確認
    result<void> device::impl::query_caps()
    {
        // --- 機能の判定 ---
        {
            const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_12_2, D3D_FEATURE_LEVEL_12_1, D3D_FEATURE_LEVEL_12_0 };
            D3D12_FEATURE_DATA_FEATURE_LEVELS data = {};
            data.NumFeatureLevels = static_cast<UINT>( std::size( levels ) );
            data.pFeatureLevelsRequested = levels;
            if( SUCCEEDED( check_feature( D3D12_FEATURE_FEATURE_LEVELS, data ) ) )
            {
                caps.feature_level = static_cast<u32>( data.MaxSupportedFeatureLevel );
            }
        }
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS data = {};
            if( SUCCEEDED( check_feature( D3D12_FEATURE_D3D12_OPTIONS, data ) ) )
            {
                caps.resource_binding_tier = static_cast<u32>( data.ResourceBindingTier );
                caps.resource_heap_tier = static_cast<u32>( data.ResourceHeapTier );
            }
        }
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS1 data = {};
            if( SUCCEEDED( check_feature( D3D12_FEATURE_D3D12_OPTIONS1, data ) ) )
            {
                caps.wave_ops = data.WaveOps != FALSE;
            }
        }
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS7 data = {};
            if( SUCCEEDED( check_feature( D3D12_FEATURE_D3D12_OPTIONS7, data ) ) )
            {
                caps.mesh_shader = data.MeshShaderTier != D3D12_MESH_SHADER_TIER_NOT_SUPPORTED;
            }
        }
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS5 data = {};
            if( SUCCEEDED( check_feature( D3D12_FEATURE_D3D12_OPTIONS5, data ) ) && data.RaytracingTier != D3D12_RAYTRACING_TIER_NOT_SUPPORTED &&
                SUCCEEDED( d3d.as( d3d5 ) ) )
            {
                caps.raytracing_tier = data.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1 ? 0x11u : 0x10u;
            }
        }
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS12 data = {};
            if( SUCCEEDED( check_feature( D3D12_FEATURE_D3D12_OPTIONS12, data ) ) )
            {
                caps.enhanced_barriers = data.EnhancedBarriersSupported != FALSE;
            }
        }
        {
            D3D12_FEATURE_DATA_ROOT_SIGNATURE data = { D3D_ROOT_SIGNATURE_VERSION_1_1 };
            if( FAILED( check_feature( D3D12_FEATURE_ROOT_SIGNATURE, data ) ) )
            {
                data.HighestVersion = D3D_ROOT_SIGNATURE_VERSION_1_0;
            }
            caps.root_signature_version = data.HighestVersion == D3D_ROOT_SIGNATURE_VERSION_1_0 ? 0x10u : 0x11u;
        }
        caps.shader_model = query_highest_shader_model();
        {
            com_ptr<IDXGIFactory5> factory5;
            BOOL allow_tearing = FALSE;
            if( SUCCEEDED( factory.as( factory5 ) ) &&
                SUCCEEDED( factory5->CheckFeatureSupport( DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow_tearing,
                                                          sizeof( allow_tearing ) ) ) )
            {
                caps.tearing = allow_tearing != FALSE;
            }
        }

        log_info( "GPU: {} (VRAM {} MB)", caps.adapter_name, caps.dedicated_video_memory / ( 1024 * 1024 ) );
        log_info( "  Feature Level {:X}.{:X} / Shader Model {}.{} / Resource Binding Tier {} / Resource Heap Tier {}",
                  caps.feature_level >> 12, ( caps.feature_level >> 8 ) & 0xF, caps.shader_model >> 4,
                  caps.shader_model & 0xF, caps.resource_binding_tier, caps.resource_heap_tier );
        log_info( "  Enhanced Barriers: {} / Mesh Shader: {} / Wave: {} / Tearing: {} / Raytracing: {}", caps.enhanced_barriers,
                  caps.mesh_shader, caps.wave_ops, caps.tearing,
                  caps.raytracing_tier == 0 ? std::string( "なし" ) : std::format( "{}.{}", caps.raytracing_tier >> 4, caps.raytracing_tier & 0xF ) );

        // --- 最小構成の確認 ---
        if( caps.resource_binding_tier < 2 )
        {
            return make_error( "Resource Binding Tier 2 以上が必要です" );
        }
        if( caps.shader_model < 0x60 )
        {
            return make_error( "Shader Model 6.0 以上が必要です" );
        }
        return {};
    }

    // graphics / compute / copy のキュー
    result<void> device::impl::create_queues()
    {
        for( u32 i = 0; i < queue_type_count; ++i )
        {
            if( auto r = queues[ i ].initialize( *this, d3d.get(), static_cast<queue_type>( i ) ); !r )
            {
                return r.error();
            }
        }
        return {};
    }

    // D3D12MA
    result<void> device::impl::create_allocator()
    {
        {
            // D3D12MA は内部で旧来の CheckFeatureSupport を使うため、作成中だけ非推奨 API の警告を抑える
            com_ptr<ID3D12InfoQueue> filter_queue;
            if( desc.debug_layer && SUCCEEDED( d3d.as( filter_queue ) ) )
            {
                D3D12_MESSAGE_ID deny_ids[] = { D3D12_MESSAGE_ID_DEPRECATED_API };
                D3D12_INFO_QUEUE_FILTER filter = {};
                filter.DenyList.NumIDs = static_cast<UINT>( std::size( deny_ids ) );
                filter.DenyList.pIDList = deny_ids;
                filter_queue->PushStorageFilter( &filter );
            }

            D3D12MA::ALLOCATOR_DESC allocator_desc = {};
            allocator_desc.Flags = static_cast<D3D12MA::ALLOCATOR_FLAGS>( D3D12MA_RECOMMENDED_ALLOCATOR_FLAGS );
            allocator_desc.pDevice = d3d.get();
            allocator_desc.pAdapter = adapter.get();
            const HRESULT hr = D3D12MA::CreateAllocator( &allocator_desc, &allocator );

            if( filter_queue )
            {
                filter_queue->PopStorageFilter();
            }
            if( FAILED( hr ) )
            {
                return hresult_error( hr, "D3D12MA::CreateAllocator" );
            }
        }
        return {};
    }

    // ディスクリプタヒープ(常駐領域の先頭 uav_table_size 個は UAV テーブル用の null ディスクリプタ)
    result<void> device::impl::create_descriptor_heaps()
    {
        // 常駐領域の先頭 uav_table_size 個を UAV テーブル用の null ディスクリプタとして予約する
        if( auto r = shader_heap.initialize( d3d.get(), persistent_descriptor_capacity, transient_descriptor_capacity,
                                             command_context::uav_table_size );
            !r )
        {
            return r.error();
        }
        {
            D3D12_UNORDERED_ACCESS_VIEW_DESC null_uav = {};
            null_uav.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            null_uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
            for( u32 i = 0; i < command_context::uav_table_size; ++i )
            {
                d3d->CreateUnorderedAccessView( nullptr, nullptr, &null_uav, shader_heap.cpu( i ) );
            }
        }
        if( auto r = uav_heap.initialize( d3d.get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, uav_descriptor_capacity,
                                          "ne.descriptor_heap.uav" );
            !r )
        {
            return r.error();
        }
        {
            // UAV テーブルの空き番号を埋める null ディスクリプタ(コピー元)
            null_uav_descriptor = uav_heap.allocate();
            D3D12_UNORDERED_ACCESS_VIEW_DESC null_desc = {};
            null_desc.Format = DXGI_FORMAT_R32_TYPELESS;
            null_desc.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
            null_desc.Buffer.NumElements = 1;
            null_desc.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
            d3d->CreateUnorderedAccessView( nullptr, nullptr, &null_desc, uav_heap.cpu( null_uav_descriptor ) );
        }
        if( auto r = rtv_heap.initialize( d3d.get(), D3D12_DESCRIPTOR_HEAP_TYPE_RTV, rtv_descriptor_capacity,
                                          "ne.descriptor_heap.rtv" );
            !r )
        {
            return r.error();
        }
        if( auto r = dsv_heap.initialize( d3d.get(), D3D12_DESCRIPTOR_HEAP_TYPE_DSV, dsv_descriptor_capacity,
                                          "ne.descriptor_heap.dsv" );
            !r )
        {
            return r.error();
        }
        return {};
    }

    // 全シェーダー共通のルートシグネチャ
    // 全パイプラインで共通のルートシグネチャ(1.1 が使えれば定義子を volatile にする)
    result<void> device::impl::create_root_signature()
    {
        const std::array samplers = {
            make_static_sampler( 0, D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_WRAP ),
            make_static_sampler( 1, D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_CLAMP ),
            make_static_sampler( 2, D3D12_FILTER_MIN_MAG_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_WRAP ),
            make_static_sampler( 3, D3D12_FILTER_MIN_MAG_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_CLAMP ),
            // シャドウマップ用の比較サンプラー(reversed-Z: 受ける側の深度 >= 記録された深度 なら光が当たる)
            make_static_sampler( 4, D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
                                 D3D12_COMPARISON_FUNC_GREATER_EQUAL ),
            // マテリアルのテクスチャ用: 異方性 16 倍、繰り返し
            make_static_sampler( 5, D3D12_FILTER_ANISOTROPIC, D3D12_TEXTURE_ADDRESS_MODE_WRAP ),
        };
        com_ptr<ID3DBlob> blob;
        com_ptr<ID3DBlob> error_blob;
        const HRESULT serialized =
            caps.root_signature_version >= 0x11
                ? serialize_root_signature<D3D12_DESCRIPTOR_RANGE1, D3D12_ROOT_PARAMETER1>( samplers, blob.put(), error_blob.put() )
                : serialize_root_signature<D3D12_DESCRIPTOR_RANGE, D3D12_ROOT_PARAMETER>( samplers, blob.put(), error_blob.put() );
        if( FAILED( serialized ) )
        {
            if( error_blob )
            {
                log_error( "{}", static_cast<const char*>( error_blob->GetBufferPointer() ) );
            }
            return hresult_error( serialized, "D3D12SerializeVersionedRootSignature" );
        }
        const HRESULT hr = d3d->CreateRootSignature( 0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS( root_signature.put() ) );
        if( FAILED( hr ) )
        {
            return hresult_error( hr, "CreateRootSignature" );
        }
        set_debug_name( root_signature.get(), "ne.root_signature" );
        return {};
    }

    // フレームごとのコマンドアロケータとコマンドリスト、copy キュー用のコマンドリスト
    result<void> device::impl::create_command_lists()
    {
        // --- フレームごとのコマンドアロケータとコマンドリスト ---
        for( u32 i = 0; i < frames_in_flight; ++i )
        {
            if( HRESULT hr = d3d->CreateCommandAllocator( D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                          IID_PPV_ARGS( command_allocators[ i ].put() ) );
                FAILED( hr ) )
            {
                return hresult_error( hr, "CreateCommandAllocator" );
            }
            set_debug_name( command_allocators[ i ].get(), std::format( "ne.command_allocator.{}", i ) );
        }
        if( HRESULT hr = d3d->CreateCommandList( 0, D3D12_COMMAND_LIST_TYPE_DIRECT, command_allocators[ 0 ].get(),
                                                 nullptr, IID_PPV_ARGS( command_list.put() ) );
            FAILED( hr ) )
        {
            return hresult_error( hr, "CreateCommandList" );
        }
        report( command_list->Close(), "ID3D12GraphicsCommandList::Close(graphics の作成)" );
        set_debug_name( command_list.get(), "ne.command_list.graphics" );

        for( u32 i = 0; i < frames_in_flight; ++i )
        {
            if( HRESULT hr = d3d->CreateCommandAllocator( D3D12_COMMAND_LIST_TYPE_COMPUTE,
                                                          IID_PPV_ARGS( compute_allocators[ i ].put() ) );
                FAILED( hr ) )
            {
                return hresult_error( hr, "CreateCommandAllocator(COMPUTE)" );
            }
            set_debug_name( compute_allocators[ i ].get(), std::format( "ne.command_allocator.compute.{}", i ) );
        }
        if( HRESULT hr = d3d->CreateCommandList( 0, D3D12_COMMAND_LIST_TYPE_COMPUTE, compute_allocators[ 0 ].get(), nullptr,
                                                 IID_PPV_ARGS( compute_list.put() ) );
            FAILED( hr ) )
        {
            return hresult_error( hr, "CreateCommandList(COMPUTE)" );
        }
        report( compute_list->Close(), "ID3D12GraphicsCommandList::Close(compute の作成)" );
        set_debug_name( compute_list.get(), "ne.command_list.compute" );

        // --- copy キュー用のコマンドリスト(アロケータは転送ごとに upload_batches から選ぶ) ---
        {
            upload_batch batch;
            if( HRESULT hr = d3d->CreateCommandAllocator( D3D12_COMMAND_LIST_TYPE_COPY, IID_PPV_ARGS( batch.allocator.put() ) );
                FAILED( hr ) )
            {
                return hresult_error( hr, "CreateCommandAllocator(COPY)" );
            }
            if( HRESULT hr = d3d->CreateCommandList( 0, D3D12_COMMAND_LIST_TYPE_COPY, batch.allocator.get(), nullptr,
                                                     IID_PPV_ARGS( copy_list.put() ) );
                FAILED( hr ) )
            {
                return hresult_error( hr, "CreateCommandList(COPY)" );
            }
            report( copy_list->Close(), "ID3D12GraphicsCommandList::Close(copy の作成)" );
            set_debug_name( copy_list.get(), "ne.command_list.copy" );
            upload_batches.push_back( std::move( batch ) );
        }

        create_timers();
        return {};
    }

    // フレームごとの定数領域
    result<void> device::impl::create_constant_buffers()
    {
        {
            D3D12MA::ALLOCATION_DESC allocation_desc = {};
            allocation_desc.HeapType = D3D12_HEAP_TYPE_UPLOAD;

            D3D12_RESOURCE_DESC resource_desc = {};
            resource_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            resource_desc.Width = transient_constants::segment_size * frames_in_flight;
            resource_desc.Height = 1;
            resource_desc.DepthOrArraySize = 1;
            resource_desc.MipLevels = 1;
            resource_desc.Format = DXGI_FORMAT_UNKNOWN;
            resource_desc.SampleDesc = { 1, 0 };
            resource_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

            if( HRESULT hr = allocator->CreateResource( &allocation_desc, &resource_desc, D3D12_RESOURCE_STATE_GENERIC_READ,
                                                        nullptr, &constants.allocation,
                                                        IID_PPV_ARGS( constants.resource.put() ) );
                FAILED( hr ) )
            {
                return hresult_error( hr, "CreateResource(定数領域)" );
            }
            set_debug_name( constants.resource.get(), "ne.transient_constants" );

            void* mapped = nullptr;
            const D3D12_RANGE no_read = { 0, 0 };
            if( HRESULT hr = constants.resource->Map( 0, &no_read, &mapped ); FAILED( hr ) )
            {
                return hresult_error( hr, "Map(定数領域)" );
            }
            constants.mapped = static_cast<std::byte*>( mapped );
            constants.gpu_address = constants.resource->GetGPUVirtualAddress();
        }
        return {};
    }

    HRESULT device::impl::check_feature( D3D12_FEATURE feature, void* data, UINT size ) const
    {
        if( d3d16 )
        {
            return d3d16->CheckFeatureSupport1( feature, data, size, NE_D3D12_SDK_VERSION );
        }
        return d3d->CheckFeatureSupport( feature, data, size );
    }

    u32 device::impl::query_highest_shader_model() const
    {
        // 新しい順に試す。ランタイムが知らない値は E_INVALIDARG になるので次へ進む
        constexpr u32 candidates[] = { 0x69, 0x68, 0x67, 0x66, 0x65, 0x64, 0x63, 0x62, 0x61, 0x60 };
        for( u32 candidate : candidates )
        {
            D3D12_FEATURE_DATA_SHADER_MODEL data = { static_cast<D3D_SHADER_MODEL>( candidate ) };
            if( SUCCEEDED( check_feature( D3D12_FEATURE_SHADER_MODEL, data ) ) )
            {
                return static_cast<u32>( data.HighestShaderModel );
            }
        }
        return 0;
    }
}
