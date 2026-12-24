#include "rhi/swap_chain_impl.h"

#include "ne/core/log.h"

#include <algorithm>
#include <cwchar>
#include <vector>

namespace ne::rhi
{
    // =========================================================================
    // swap_chain::impl
    // =========================================================================

    swap_chain::impl::~impl()
    {
        std::unique_lock<std::recursive_mutex> lock;
        if( owner )
        {
            lock = std::unique_lock( owner->resource_mutex );   // RTV を返す
            NE_ASSERT( std::find( owner->present_list.begin(), owner->present_list.end(), this ) ==
                       owner->present_list.end() );
            owner->graphics_queue().wait( last_used_fence );
        }
        release_views();
        native.reset();
        if( waitable )
        {
            CloseHandle( waitable );
        }
    }

    result<void> swap_chain::impl::initialize( device::impl& owner_device, const swap_chain_desc& desc )
    {
        if( !desc.window )
        {
            return make_error( "swap_chain_desc::window が指定されていません" );
        }
        if( desc.buffer_count < 2 || desc.buffer_count > DXGI_MAX_SWAP_CHAIN_BUFFERS )
        {
            return make_error( "swap_chain_desc::buffer_count は 2 以上 16 以下にしてください" );
        }

        owner = &owner_device;
        hwnd = static_cast<HWND>( desc.window );
        width = std::max( desc.width, 1u );
        height = std::max( desc.height, 1u );
        buffer_count = desc.buffer_count;
        view_format = desc.view_format;
        sdr_view_format = desc.view_format;
        dxgi_view_format = to_dxgi( desc.view_format );
        hdr_requested = desc.hdr;
        vsync = desc.vsync;
        tearing = owner_device.caps.tearing;
        name = desc.debug_name.empty() ? std::string( "ne.swap_chain" ) : std::string( desc.debug_name );

        flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        if( tearing )
        {
            flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
        }

        DXGI_SWAP_CHAIN_DESC1 sc = {};
        sc.Width = width;
        sc.Height = height;
        sc.Format = strip_srgb( dxgi_view_format );   // flip モデルは sRGB を直接指定できないので RTV 側で sRGB にする
        sc.Stereo = FALSE;
        sc.SampleDesc = { 1, 0 };
        sc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT | DXGI_USAGE_SHADER_INPUT;   // UI が後ろをぼかすときに読む
        sc.BufferCount = buffer_count;
        sc.Scaling = DXGI_SCALING_NONE;
        sc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        sc.AlphaMode = DXGI_ALPHA_MODE_UNSPECIFIED;
        sc.Flags = flags;

        com_ptr<IDXGISwapChain1> swap_chain1;
        if( HRESULT hr = owner_device.factory->CreateSwapChainForHwnd( owner_device.graphics_queue().native(), hwnd, &sc,
                                                                       nullptr, nullptr, swap_chain1.put() );
            FAILED( hr ) )
        {
            return hresult_error( hr, "CreateSwapChainForHwnd" );
        }
        if( HRESULT hr = swap_chain1.as( native ); FAILED( hr ) )
        {
            return hresult_error( hr, "IDXGISwapChain3 の取得" );
        }

        owner_device.factory->MakeWindowAssociation( hwnd, DXGI_MWA_NO_ALT_ENTER );

        native->SetMaximumFrameLatency( frames_in_flight );
        waitable = native->GetFrameLatencyWaitableObject();

        if( auto created = create_views(); !created )
        {
            return created.error();
        }
        if( auto updated = update_display(); !updated )
        {
            return updated.error();
        }
        return {};
    }

    // ウィンドウが今いるモニターの DXGI の出力を探す
    void swap_chain::impl::query_display( HMONITOR new_monitor )
    {
        monitor = new_monitor;
        display = {};
        if( !display_factory || !display_factory->IsCurrent() )
        {
            display_factory.reset();
            if( FAILED( CreateDXGIFactory2( 0, IID_PPV_ARGS( display_factory.put() ) ) ) )
            {
                return;
            }
        }
        com_ptr<IDXGIAdapter1> adapter;
        for( UINT a = 0; display_factory->EnumAdapters1( a, adapter.put() ) != DXGI_ERROR_NOT_FOUND; ++a )
        {
            com_ptr<IDXGIOutput> output;
            for( UINT o = 0; adapter->EnumOutputs( o, output.put() ) != DXGI_ERROR_NOT_FOUND; ++o )
            {
                com_ptr<IDXGIOutput6> output6;
                DXGI_OUTPUT_DESC1 desc = {};
                if( FAILED( output.as( output6 ) ) || FAILED( output6->GetDesc1( &desc ) ) || desc.Monitor != new_monitor )
                {
                    continue;
                }
                display.hdr = desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
                display.min_luminance = desc.MinLuminance;
                display.max_luminance = desc.MaxLuminance;
                display.max_full_frame_luminance = desc.MaxFullFrameLuminance;
                query_sdr_white();
                return;
            }
        }
    }

    // Windows の「SDR コンテンツの明るさ」(DisplayConfig。GDI のデバイス名でモニターを対応させる)
    void swap_chain::impl::query_sdr_white()
    {
        sdr_white_checked = GetTickCount64();
        MONITORINFOEXW info = {};
        info.cbSize = sizeof( info );
        if( !monitor || !GetMonitorInfoW( monitor, &info ) )
        {
            return;
        }
        UINT32 path_count = 0;
        UINT32 mode_count = 0;
        if( GetDisplayConfigBufferSizes( QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count ) != ERROR_SUCCESS )
        {
            return;
        }
        std::vector<DISPLAYCONFIG_PATH_INFO> paths( path_count );
        std::vector<DISPLAYCONFIG_MODE_INFO> modes( mode_count );
        if( QueryDisplayConfig( QDC_ONLY_ACTIVE_PATHS, &path_count, paths.data(), &mode_count, modes.data(), nullptr ) != ERROR_SUCCESS )
        {
            return;
        }
        for( UINT32 i = 0; i < path_count; ++i )
        {
            DISPLAYCONFIG_SOURCE_DEVICE_NAME source = {};
            source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
            source.header.size = sizeof( source );
            source.header.adapterId = paths[ i ].sourceInfo.adapterId;
            source.header.id = paths[ i ].sourceInfo.id;
            if( DisplayConfigGetDeviceInfo( &source.header ) != ERROR_SUCCESS || std::wcscmp( source.viewGdiDeviceName, info.szDevice ) != 0 )
            {
                continue;
            }
            DISPLAYCONFIG_SDR_WHITE_LEVEL white = {};
            white.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL;
            white.header.size = sizeof( white );
            white.header.adapterId = paths[ i ].targetInfo.adapterId;
            white.header.id = paths[ i ].targetInfo.id;
            if( DisplayConfigGetDeviceInfo( &white.header ) == ERROR_SUCCESS )
            {
                display.sdr_white = static_cast<float>( white.SDRWhiteLevel ) / 1000.0f * 80.0f;   // 1000 が 80 nit
            }
            return;
        }
    }

    result<bool> swap_chain::impl::update_display()
    {
        NE_ASSERT( !owner->in_frame );   // フレームの外で呼ぶ(バックバッファを作り直すことがある)
        const HMONITOR current = MonitorFromWindow( hwnd, MONITOR_DEFAULTTONEAREST );
        if( current != monitor || !display_factory || !display_factory->IsCurrent() )
        {
            query_display( current );   // 別のモニターへ動いた、HDR の設定を変えた、つないだ・外した
        }
        else if( GetTickCount64() - sdr_white_checked >= 1000 )
        {
            query_sdr_white();   // 明るさの設定は DXGI に知らせが来ないので、ときどき調べる
        }
        const bool use_hdr = hdr_requested && display.hdr;
        if( use_hdr == hdr_active )
        {
            return false;
        }
        if( auto applied = apply_color_space( use_hdr ); !applied )
        {
            return applied.error();
        }
        return true;
    }

    result<void> swap_chain::impl::apply_color_space( bool use_hdr )
    {
        const format new_format = use_hdr ? format::r10g10b10a2_unorm : sdr_view_format;
        const DXGI_COLOR_SPACE_TYPE color_space = use_hdr ? DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020 : DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
        const auto rebuild = [ & ]( format f ) -> result<void> {
            owner->graphics_queue().wait( last_used_fence );
            release_views();
            const DXGI_FORMAT previous = dxgi_view_format;
            dxgi_view_format = to_dxgi( f );
            if( HRESULT hr = native->ResizeBuffers( buffer_count, width, height, strip_srgb( dxgi_view_format ), flags ); FAILED( hr ) )
            {
                dxgi_view_format = previous;   // 失敗しても前のバッファは残る: ビューを作り直して、そのまま使える状態に戻す
                (void)create_views();
                return hresult_error( hr, "IDXGISwapChain::ResizeBuffers" );
            }
            view_format = f;
            return create_views();
        };
        if( new_format != view_format )
        {
            if( auto rebuilt = rebuild( new_format ); !rebuilt )
            {
                return rebuilt.error();
            }
        }
        UINT support = 0;
        if( FAILED( native->CheckColorSpaceSupport( color_space, &support ) ) || !( support & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT ) ||
            FAILED( native->SetColorSpace1( color_space ) ) )
        {
            if( !use_hdr )
            {
                return {};   // SDR の色空間は既定のまま
            }
            log_warning( "HDR10 の色空間を使えないので SDR で出します" );
            hdr_active = false;
            hdr_requested = false;
            return rebuild( sdr_view_format );
        }
        hdr_active = use_hdr;
        log_info( "{}: {} で出します(モニターの最大 {:.0f} nit、SDR の白 {:.0f} nit)", name, use_hdr ? "HDR10" : "SDR", display.max_luminance,
                  display.sdr_white );
        return {};
    }

    result<void> swap_chain::impl::create_views()
    {
        buffers.resize( buffer_count );
        rtvs.resize( buffer_count, cpu_descriptor_heap::invalid_index );
        const DXGI_FORMAT raw_format = strip_srgb( dxgi_view_format );
        raw_rtvs.resize( buffer_count, cpu_descriptor_heap::invalid_index );
        srvs.resize( buffer_count, shader_visible_heap::invalid_index );

        for( u32 i = 0; i < buffer_count; ++i )
        {
            if( HRESULT hr = native->GetBuffer( i, IID_PPV_ARGS( buffers[ i ].put() ) ); FAILED( hr ) )
            {
                return hresult_error( hr, "IDXGISwapChain::GetBuffer" );
            }
            set_debug_name( buffers[ i ].get(), std::format( "{}.back_buffer.{}", name, i ) );

            const u32 rtv = owner->rtv_heap.allocate();
            if( rtv == cpu_descriptor_heap::invalid_index )
            {
                return make_error( "RTV ディスクリプタが足りません" );
            }
            rtvs[ i ] = rtv;

            const u32 srv = owner->shader_heap.allocate_persistent();
            if( srv == shader_visible_heap::invalid_index )
            {
                return make_error( "SRV ディスクリプタが足りません" );
            }
            srvs[ i ] = srv;
            D3D12_SHADER_RESOURCE_VIEW_DESC srv_desc = {};
            srv_desc.Format = raw_format;
            srv_desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            srv_desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            srv_desc.Texture2D.MipLevels = 1;
            owner->d3d->CreateShaderResourceView( buffers[ i ].get(), &srv_desc, owner->shader_heap.cpu( srv ) );

            D3D12_RENDER_TARGET_VIEW_DESC rtv_desc = {};
            rtv_desc.Format = dxgi_view_format;
            rtv_desc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
            owner->d3d->CreateRenderTargetView( buffers[ i ].get(), &rtv_desc, owner->rtv_heap.cpu( rtv ) );

            if( raw_format == dxgi_view_format )
            {
                raw_rtvs[ i ] = rtv;
                continue;
            }
            const u32 raw_rtv = owner->rtv_heap.allocate();
            if( raw_rtv == cpu_descriptor_heap::invalid_index )
            {
                return make_error( "RTV ディスクリプタが足りません" );
            }
            raw_rtvs[ i ] = raw_rtv;
            rtv_desc.Format = raw_format;
            owner->d3d->CreateRenderTargetView( buffers[ i ].get(), &rtv_desc, owner->rtv_heap.cpu( raw_rtv ) );
        }
        return {};
    }

    void swap_chain::impl::release_views()
    {
        for( u32 rtv : rtvs )
        {
            if( rtv != cpu_descriptor_heap::invalid_index && owner )
            {
                owner->rtv_heap.free( rtv );
            }
        }
        for( std::size_t i = 0; i < raw_rtvs.size(); ++i )
        {
            const u32 rtv = raw_rtvs[ i ];
            if( rtv != cpu_descriptor_heap::invalid_index && owner && ( i >= rtvs.size() || rtv != rtvs[ i ] ) )
            {
                owner->rtv_heap.free( rtv );
            }
        }
        for( u32 srv : srvs )
        {
            if( srv != shader_visible_heap::invalid_index && owner )
            {
                owner->shader_heap.free_persistent( srv );   // 使ったフレームの完了は待った後
            }
        }
        srvs.clear();
        raw_rtvs.clear();
        rtvs.clear();
        buffers.clear();
    }

    result<void> swap_chain::impl::resize( u32 new_width, u32 new_height )
    {
        NE_ASSERT( !owner->in_frame );   // フレームの外で呼ぶ

        new_width = std::max( new_width, 1u );
        new_height = std::max( new_height, 1u );
        if( new_width == width && new_height == height )
        {
            return {};
        }

        // GPU 全体ではなく、このスワップチェーンを最後に使ったフレームだけを待つ
        owner->graphics_queue().wait( last_used_fence );
        release_views();

        if( HRESULT hr = native->ResizeBuffers( buffer_count, new_width, new_height, DXGI_FORMAT_UNKNOWN, flags );
            FAILED( hr ) )
        {
            (void)create_views();   // 失敗しても前のバッファは残る: ビューを作り直して、前の大きさのまま使える状態に戻す
            return hresult_error( hr, "IDXGISwapChain::ResizeBuffers" );
        }
        width = new_width;
        height = new_height;
        return create_views();
    }

    void swap_chain::impl::wait_until_ready()
    {
        if( waited || !waitable )
        {
            return;
        }
        WaitForSingleObjectEx( waitable, 1000, TRUE );
        waited = true;
    }

    void swap_chain::impl::present()
    {
        const bool wait = vsync.load( std::memory_order_relaxed );   // 途中で変わっても、間隔とフラグが食い違わないように 1 回だけ読む
        const UINT interval = wait ? 1 : 0;
        const UINT present_flags = ( !wait && tearing ) ? DXGI_PRESENT_ALLOW_TEARING : 0;
        const HRESULT hr = native->Present( interval, present_flags );
        waited = false;

        owner->report( hr, "IDXGISwapChain::Present" );
    }

    // =========================================================================
    // swap_chain
    // =========================================================================

    swap_chain::swap_chain( std::unique_ptr<impl> swap_chain_impl ) : m_impl( std::move( swap_chain_impl ) ) {}

    swap_chain::~swap_chain() = default;

    u32 swap_chain::width() const noexcept
    {
        return m_impl->width;
    }

    u32 swap_chain::height() const noexcept
    {
        return m_impl->height;
    }

    format swap_chain::view_format() const noexcept
    {
        return m_impl->view_format;
    }

    u32 swap_chain::bindless_index() const noexcept
    {
        return m_impl->srvs[ m_impl->native->GetCurrentBackBufferIndex() ];
    }

    result<void> swap_chain::resize( u32 pixel_width, u32 pixel_height )
    {
        const std::scoped_lock lock( m_impl->owner->resource_mutex );   // RTV を作り直す
        return m_impl->resize( pixel_width, pixel_height );
    }

    void swap_chain::set_vsync( bool enabled ) noexcept
    {
        m_impl->vsync.store( enabled, std::memory_order_relaxed );
    }

    bool swap_chain::vsync() const noexcept
    {
        return m_impl->vsync.load( std::memory_order_relaxed );
    }

    void swap_chain::set_hdr( bool enabled ) noexcept
    {
        m_impl->hdr_requested = enabled;
    }

    bool swap_chain::hdr_requested() const noexcept
    {
        return m_impl->hdr_requested;
    }

    bool swap_chain::hdr() const noexcept
    {
        return m_impl->hdr_active;
    }

    result<bool> swap_chain::update_display()
    {
        const std::scoped_lock lock( m_impl->owner->resource_mutex );   // 形式が変われば RTV を作り直す
        return m_impl->update_display();
    }

    const display_info& swap_chain::display() const noexcept
    {
        return m_impl->display;
    }
}
