// 水面の波の表(エンジンの内部)。水面の法線(terrain_water.hlsl)と水底の光の網(terrain_caustics.hlsl)が読む波を、ここだけで決める。
// - 帯: 波長は一番長い波長(water_look::wave_length)から一定の割合ずつ短く。どの帯も同じ険しさ(振幅 ∝ 波長)
// - 帯の 1 つ 1 つを、帯の中で波長と向きを散らしたいくつかの波に分ける(振幅は 1/√個数。傾きの大きさの合計は同じ)。
//   本物の水面は連続したいろいろな波の重なり。少ない数の正弦波だと縞と格子の模様が見える(4 つではっきり、12 でも水底の光の網は
//   菱形の格子になる)。値ノイズのさざ波で規則を崩す方法は、向きの無い丸い斑になり、波の峰の筋にならない
// - 向きは風の向きの ±63° に散らす。速さは深い水の波(ω = √(g k))× water_look::wave_speed
#pragma once

#include "ne/terrain/gpu_terrain.h"

#include "interop/terrain.h"

#include <array>
#include <span>

namespace ne::terrain
{
    // 波の表(前から count 個が波。波長の長い順)
    struct wave_list
    {
        std::array<shader::terrain_wave, shader::terrain_max_waves> waves{};
        u32 count = 0;

        std::span<const shader::terrain_wave> view() const noexcept { return std::span( waves ).first( count ); }
    };

    // 水面の波
    [[nodiscard]] wave_list water_waves( const water_look& look );

    // 水底の光の網を作るときの波: 水面の波を、一辺 size メートルの繰り返しに合うよう波数を「大きさの中に整数個」へ丸めたもの。
    // 丸めて 0 になる長い波は入れない(長い波は光をほとんど集めない)。water_look::caustics_shortest_wave より短い波は弱める
    // (半分の波長で無し、1.5 倍から全部)。無くなった波は表に入れない
    [[nodiscard]] wave_list caustics_waves( const water_look& look, float size );

    // 波を重ねた水面の傾きの大きさの二乗平均の平方根(波 1 つの傾きの分散は 傾きの振幅² ÷ 2)
    [[nodiscard]] float slope_deviation( std::span<const shader::terrain_wave> waves ) noexcept;

    // 水面の波の表と、水底の光の網の波の表。波の設定(と繰り返しの大きさ)が変わったときだけ作り直す
    class wave_tables
    {
    public:
        void update( const water_look& look, float caustics_size );
        const wave_list& surface() const noexcept { return m_surface; }
        const wave_list& caustics() const noexcept { return m_caustics; }

    private:
        struct settings
        {
            float wave_height = -1.0f;   // まだ作っていない
            float wave_length = 0.0f;
            float wave_speed = 0.0f;
            float shortest_wave = 0.0f;
            float caustics_size = 0.0f;
            bool operator==( const settings& ) const = default;
        };
        settings m_settings;
        wave_list m_surface;
        wave_list m_caustics;
    };
}
