#pragma once

// 光を求める機能(ne.lighting、ne.forward、マテリアルとメッシュの確認)とベイク(ne.light_probes、ne.lightmaps)が共有する、
// 光の値の準備(engine/src/render/features の中だけで読む)。
//   make_environment_light( view, brdf_lut ): 環境光の定数(shader::environment_light。シェーダーは ne/environment.hlsli で読む)

#include "ne/render/render_feature.h"

#include "ne/interop/environment.h"

namespace ne::render::features
{
    // このビューの環境光の定数(シェーダーの定数にそのままコピーする。背景は ne.environment_background)。
    // view.parameters の environment_lighting の環境マップが読み終わっていれば IBL(SH・キューブ・回転・強さ)、
    // 無ければ render_view::light の半球の色だけ(cube は invalid_index)。brdf_lut はスペキュラの BRDF の表のバインドレス番号(feature_context::brdf_lut())
    shader::environment_light make_environment_light( const render_view& view, u32 brdf_lut = shader::invalid_index );
}
