#pragma once

// 選んだ物の輪郭線(描画の機能 ne.outline)で光らせるもの。view.parameters に入れる。
// 線の見た目(太さ・色・濃さ)は機能のパラメータ。エディタは editor::outline_targets()(ne/editor/selection.h)で、
// 選んだエンティティとその子孫のメッシュを集める。

#include <entt/entity/entity.hpp>

#include <vector>

namespace ne::render
{
    struct selection_outline
    {
        std::vector<entt::entity> entities;   // 常駐描画シーンのインスタンスのエンティティ(無いものは飛ばす)
    };
}
