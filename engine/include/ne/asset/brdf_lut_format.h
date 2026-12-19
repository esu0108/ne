#pragma once

// split-sum の BRDF の表(環境光のスペキュラ。Karis 2013)。GGX と Smith の高さ相関の可視項(ne/brdf.hlsli)だけで決まり、環境に依らないので、
// エンジンの共通のデータとして 1 つだけ持つ。
//
// - 元: engine/data/brdf_lut.bin(ne_cook_cli --brdf-lut <出力> で GPU で作り直せる)。ビルドで <シェーダーのフォルダ>/ne.brdf_lut.bin にコピーする
// - 中身: size × size の R16G16_FLOAT を行ごとに詰めたもの(ヘッダー無し)。画素 (x, y) の中心は n·v = ( x + 0.5 ) ÷ size、
//   粗さ(見た目の roughness。α = r²)= ( y + 0.5 ) ÷ size。R = F0 の係数、G = F90 の係数(ne_surface_f90。反射率の低い面ほど下がる)
// - シェーダーは ne_environment_brdf_lut()(shaders/ne/environment.hlsli)で読む

#include "ne/core/types.h"

namespace ne::asset::brdf_lut_format
{
    inline constexpr u32 size = 128;
    inline constexpr u32 sample_count = 1024;   // 作るときの重要度サンプリングの数
    inline constexpr u32 pixel_bytes = 4;       // 1 ピクセルのバイト数(R16G16_FLOAT)
    inline constexpr u64 file_size = u64{ size } * size * pixel_bytes;
    inline constexpr const char* file_name = "ne.brdf_lut.bin";   // シェーダーのフォルダの中
}
