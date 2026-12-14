#pragma once

// ビューごとの共通の定数(b2。shader::view_constants)を render_view から作る。renderer::draw() がビューごとに 1 回呼び、
// render_graph::set_view_constants() で全部のパスに置く。テストは偽の rhi に送られた値とこれを比べる

#include "ne/interop/view.h"
#include "ne/render/render_feature.h"

namespace ne::render
{
    // prepare_view()(ジッター)と前のフレームのカメラを入れた後の view から作る
    shader::view_constants make_view_constants( const render_view& view ) noexcept;
}
