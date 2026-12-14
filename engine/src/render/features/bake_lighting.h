#pragma once

// ベイク(ne.light_probes と ne.lightmaps)で当たった面を照らす光(bake_shading.hlsli と light_probe_shading.hlsli が読む)。どちらもメインのカメラによらず、
// view の太陽と環境光(make_environment_light()。読み終わった環境マップがあればその SH とキューブ)を使う

#include "ne/render/render_feature.h"

#include "interop/bake_lighting.h"

namespace ne::render::features
{
    // 当たった面を照らす光。ライトプローブ(light_probes / light_probe_index)は無し(invalid_index。記録のときに入れる)
    shader::bake_lighting make_bake_lighting( const render_view& view );
}
