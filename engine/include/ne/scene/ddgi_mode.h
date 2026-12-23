#pragma once

// DDGI のボリュームの更新のしかた(ddgi_mode)。scene と render が同じ型を使う。

#include "ne/core/types.h"

namespace ne::scene
{
    // DDGI のボリュームの更新のしかた(scene::ddgi_volume::mode。描画は render::ddgi_mode として同じ型を使う)
    enum class ddgi_mode : u8
    {
        baked,     // 太陽が動かないシーン向け: ベイクして保存し、光や静的な物が変わったときだけベイクし直す
        dynamic,   // 太陽が動くシーン向け: 光が変わっている間、カメラに近いプローブから少しずつ撮り直して前の値と混ぜ続ける
    };
}
