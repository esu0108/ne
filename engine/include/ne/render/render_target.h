#pragma once

// 描く先(renderer::draw())。スワップチェーンのバックバッファか、テクスチャ(使い方 render_target | shader_resource)。
// テクスチャは描き終えると shader_resource の状態になる(UI が画像として読める。app::view_target)

#include "ne/core/types.h"
#include "ne/rhi/types.h"

namespace ne::rhi
{
    class swap_chain;
}

namespace ne::render
{
    struct render_target
    {
        rhi::swap_chain* swap_chain = nullptr;
        rhi::texture_handle texture;
        u32 width = 0;
        u32 height = 0;
        rhi::format format = rhi::format::unknown;
        rhi::resource_state state = rhi::resource_state::common;   // テクスチャの、描く前の状態

        static render_target back_buffer( rhi::swap_chain& target ) noexcept;   // スワップチェーンの今のバックバッファを描く先にする
        bool valid() const noexcept { return swap_chain != nullptr || ( texture && width > 0 && height > 0 ); }
    };
}
