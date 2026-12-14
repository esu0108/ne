#pragma once

// ライトプローブのボリュームの更新のしかた(light_probe_mode)。scene と render が同じ型を使う。

#include "ne/core/types.h"

namespace ne::scene
{
    // ライトプローブのボリュームの更新のしかた(scene::light_probe_volume::mode。描画は render::light_probe_mode として同じ型を使う)
    enum class light_probe_mode : u8
    {
        baked,     // 太陽が動かないシーン向け: ベイクして保存し、光や静的な物が変わったときだけベイクし直す
        dynamic,   // 太陽が動くシーン向け: 光が変わっている間、カメラに近いプローブから少しずつ撮り直して前の値と混ぜ続ける
    };
}
