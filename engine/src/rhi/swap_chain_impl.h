#pragma once

#include "ne/rhi/swap_chain.h"

#include "rhi/device_impl.h"

#include <atomic>
#include <string>
#include <vector>

namespace ne::rhi
{
    struct swap_chain::impl
    {
        ~impl();

        result<void> initialize( device::impl& owner_device, const swap_chain_desc& desc );
        result<void> resize( u32 new_width, u32 new_height );

        // フレームの先頭で1回だけ、DXGI がバックバッファを受け付けられるようになるまで待つ
        void wait_until_ready();
        void present();

        result<bool> update_display();
        void query_display( HMONITOR new_monitor );   // DXGI の出力と、SDR の白の明るさ
        void query_sdr_white();
        result<void> apply_color_space( bool use_hdr );   // バックバッファの形式と色空間を替える

        result<void> create_views();
        void release_views();

        device::impl* owner = nullptr;
        com_ptr<IDXGISwapChain3> native;
        HANDLE waitable = nullptr;
        HWND hwnd = nullptr;

        std::vector<com_ptr<ID3D12Resource>> buffers;
        std::vector<u32> rtvs;
        std::vector<u32> raw_rtvs;   // sRGB の変換をしない RTV(color_attachment::raw_view)。形式が sRGB でなければ rtvs と同じ

        std::vector<u32> srvs;       // sRGB の変換をしない SRV(バインドレス)

        u32 width = 0;
        u32 height = 0;
        u32 buffer_count = 0;
        format view_format = format::unknown;
        format sdr_view_format = format::unknown;   // SDR のときの view_format(desc のもの)
        DXGI_FORMAT dxgi_view_format = DXGI_FORMAT_UNKNOWN;
        UINT flags = 0;
        std::atomic<bool> vsync = true;   // ゲームスレッドが変え、描画スレッドが読む
        bool tearing = false;
        bool waited = false;

        // HDR
        bool hdr_requested = false;
        bool hdr_active = false;
        display_info display;
        HMONITOR monitor = nullptr;
        com_ptr<IDXGIFactory2> display_factory;   // モニターを調べる(IsCurrent() が false なら作り直す)
        u64 sdr_white_checked = 0;                  // SDR の白を調べた時刻(GetTickCount64。1 秒ごと)

        u64 last_used_fence = 0;   // このスワップチェーンを最後に使ったフレームの graphics フェンス値
        std::string name;
    };
}
