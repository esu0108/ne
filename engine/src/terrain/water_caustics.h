// 水底の光の網(コースティクス)のテクスチャの作り方(エンジンの内部)。ne.terrain_water(terrain_water_feature.cpp)が使う。
// シェーダーは terrain_caustics.hlsl。
// 毎フレーム、水面の格子の頂点を太陽の光が屈折して進む向きに水底へ写して描き、届いた光を数える(光の量を保つ)。テクスチャは繰り返して敷く。
// 見える画素が無いフレーム(水が遠い・手前の物に隠れている)は、GPU が調べて描く数を 0 のままにする
#pragma once

#include "water_waves.h"

#include "ne/render/render_feature.h"

#include <glm/glm.hpp>

#include <optional>

namespace ne::terrain
{
    // テクスチャ 1 枚の大きさ(メートル。water_look::caustics_size)と一辺のテクセル(32 の倍数に丸める)
    struct caustics_layout
    {
        float size = 0.0f;
        u32 resolution = 0;
    };
    [[nodiscard]] caustics_layout caustics_layout_of( const water_look& look ) noexcept;

    // 作るときの定数。waves は繰り返しに合わせた波(caustics_waves( look, 大きさ ))、sun は太陽への向き(単位)。
    // 作らないなら空: 強さが 0、波が無い、太陽が地平線の下
    // - 水面の格子は 2 テクセルごと
    // - 繰り返しの 1 つ分の外に余白: 外から入ってくる光。傾きのばらつきの 4 倍の傾きで、一番深い水深まで沈む間にずれる距離まで
    //   (繰り返しの半分で抑える)
    [[nodiscard]] std::optional<shader::terrain_caustics_frame> make_caustics_frame( const water_look& look, const wave_list& waves, const glm::vec3& sun,
                                                                                      float time );

    // 光の網のテクスチャを作るパス
    class caustics_passes
    {
    public:
        static result<caustics_passes> create( const render::feature_context& context );

        struct output
        {
            render::rg_texture texture;   // mip 付きのテクスチャ
            render::rg_buffer use;        // このフレームに作ったか(shader::terrain_caustics_use)。無ければいつも作る
        };

        // surface_depth は水面の深度(半分の解像度。water_reflections::guide_desc)、scene_depth は水を描く前の深度。
        // surface_depth が無ければ、調べずにいつも作る
        output add( render::render_graph& graph, const shader::terrain_caustics_frame& frame, render::rg_texture surface_depth, render::rg_texture scene_depth ) const;

    private:
        caustics_passes() = default;

        rhi::unique_pipeline m_use;    // 見える画素があるかを調べる
        rhi::unique_pipeline m_shifts; // 格子の点ごとに、光が横へずれる量を求める
        rhi::unique_pipeline m_draw;   // 水面の格子を水底へ写して描く(加算)
        rhi::unique_pipeline m_mips;   // mip 付きのテクスチャへ写す
        rhi::unique_handle<rhi::command_signature_handle> m_draw_signature;
        rhi::unique_handle<rhi::command_signature_handle> m_dispatch_signature;
    };
}
