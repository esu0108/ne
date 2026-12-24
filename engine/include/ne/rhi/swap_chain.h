#pragma once

// ウィンドウ 1 つ分のスワップチェーン(rhi::swap_chain)と、ウィンドウがいるモニターの情報。

#include "ne/core/result.h"
#include "ne/rhi/types.h"

#include <memory>

namespace ne::rhi
{
    struct swap_chain_desc
    {
        void* window = nullptr;                    // HWND(ne::platform::window::native_handle())
        u32 width = 0;
        u32 height = 0;
        format view_format = format::r8g8b8a8_unorm_srgb;   // バックバッファのビュー(RTV)の形式(sRGB でもよい)
        u32 buffer_count = 3;
        bool vsync = true;
        bool hdr = false;                          // モニターの HDR が有効なら HDR10(R10G10B10A2、PQ、Rec.2020)で出す
        std::string_view debug_name;
    };

    // ウィンドウが今いるモニター(swap_chain::display())
    struct display_info
    {
        bool hdr = false;                       // Windows の設定で HDR が有効(出力の色空間が PQ / Rec.2020)
        float min_luminance = 0.0f;             // モニターの最小の輝度(nit。0 なら分からない)
        float max_luminance = 0.0f;             // モニターの最大の輝度(nit。画面の小さな範囲で出せる明るさ。0 なら分からない)
        float max_full_frame_luminance = 0.0f;  // モニターの最大の輝度(nit。画面全体で出せる明るさ。0 なら分からない)
        float sdr_white = 0.0f;                 // Windows の「SDR コンテンツの明るさ」(SDR の白の nit。0 なら分からない)
    };

    // ウィンドウ1つ分のスワップチェーン。device が1つで、ウィンドウごとにこれを持つ。
    // device より先に破棄すること。
    class swap_chain final : non_copyable
    {
    public:
        struct impl;

        ~swap_chain();

        u32 width() const noexcept;
        u32 height() const noexcept;
        format view_format() const noexcept;
        // 今のバックバッファのバインドレス番号(Texture2D g_textures[]。sRGB の変換をしない: 書いた値がそのまま読める)。
        // 読む間は shader_resource の状態にする
        u32 bindless_index() const noexcept;

        // サイズを変える。このスワップチェーンを最後に使ったフレームの完了だけを待つ
        result<void> resize( u32 pixel_width, u32 pixel_height );

        void set_vsync( bool enabled ) noexcept;   // 次の Present から。どのスレッドからでもよい
        bool vsync() const noexcept;

        // HDR10 で出すか(モニターの HDR が有効なときだけ)。次の update_display() から
        void set_hdr( bool enabled ) noexcept;
        bool hdr_requested() const noexcept;
        bool hdr() const noexcept;   // 今 HDR10 で出している(view_format() は r10g10b10a2_unorm)

        // フレームの外で毎フレーム呼ぶ(resize() と同じ所)。ウィンドウが別のモニターへ動いた・モニターの設定が変わったら
        // 調べ直し、HDR10 と SDR を切り替える(バックバッファを作り直す)。形式が変わったら true
        result<bool> update_display();
        const display_info& display() const noexcept;

        // 実装(engine/src/rhi の中だけ)
        impl& internal() noexcept { return *m_impl; }
        explicit swap_chain( std::unique_ptr<impl> swap_chain_impl );

    private:
        std::unique_ptr<impl> m_impl;
    };
}
