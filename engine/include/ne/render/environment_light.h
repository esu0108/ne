#pragma once

// 環境光の定数(shader::environment_light。シェーダーは ne/environment.hlsli で読む)をビューから作る。
// 光を求める組み込みの機能と、自分で光を求める機能(水面のように、独自のシェーディングをするもの)が使う。

#include "ne/render/render_feature.h"

#include "ne/interop/environment.h"

namespace ne::render
{
    // このビューの環境光の定数(シェーダーの定数にそのままコピーする)。
    // view.parameters の environment_lighting の環境マップが読み終わっていれば IBL(SH・キューブ・回転・強さ)、
    // 無ければ render_view::light の半球の色だけ(cube は invalid_index)。brdf_lut はスペキュラの BRDF の表のバインドレス番号(feature_context::brdf_lut())。
    // ne.atmosphere の sky_lighting は prepare_view() で空の環境を入れるので、どの機能の build() でも空の環境光が読める
    shader::environment_light environment_light_of( const render_view& view, u32 brdf_lut = shader::invalid_index );
}
