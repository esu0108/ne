// 水面の反射(エンジンの内部)。ne.terrain_water(terrain_water_feature.cpp)が、水面の深度(半分の解像度)を描いてから add() を呼ぶ。
// シェーダーは terrain_water_reflections.hlsl、決まりは interop/water_reflections.h。
// - 画面内: 水を描く前の scene_color と scene_depth(と深度のピラミッド)
// - 地形: 本体と遠景の層の高さ(地面 + 森の密度 × 樹冠の高さ)。当たった所の色は、マテリアルのレイヤーの平均の色と覆いの色に太陽と空の光
// - 時間方向: 鏡の向こうの点で前のフレームから読む(history_texture)
#pragma once

#include "ne/render/depth_pyramid.h"
#include "ne/render/render_feature.h"

#include "terrain_draw.h"

#include "interop/water_reflections.h"

namespace ne::terrain::detail
{
    class water_reflections
    {
    public:
        static result<water_reflections> create( const render::feature_context& context );

        // 水面の深度(半分の解像度、D32)の形。scene_color の大きさから
        static render::rg_texture_desc guide_desc( u32 width, u32 height ) noexcept;
        // 水面の深度を描くパイプライン(水面の頂点シェーダー + terrain_water_guide_ps。色は書かない)
        rhi::pipeline_handle guide_pipeline() const noexcept { return m_guide.get(); }

        struct inputs
        {
            render::rg_texture guide;   // 水面の深度(guide_desc)
            render::rg_texture color;   // 水を描く前の scene_color
            render::rg_texture depth;   // 水を描く前の scene_depth
            const terrain_view* source = nullptr;
            const terrain_layers* layers = nullptr;
            const terrain_layer_buffers* buffers = nullptr;   // 高さ(全部の層)
            const shader::terrain_water_frame* water = nullptr;   // 水面のフレームの定数(マテリアル・環境・太陽)
        };

        struct traced
        {
            render::rg_texture color;      // rgba16f(rgb = 当たった光 × 当たった割合、a = 当たった割合)
            render::rg_texture distance;   // r32f(当たった距離)
        };

        traced add( render::render_graph& graph, const inputs& in ) const;

    private:
        water_reflections( rhi::unique_pipeline guide, rhi::unique_pipeline trace, rhi::unique_pipeline temporal, render::depth_pyramid pyramid )
            : m_guide( std::move( guide ) ), m_trace( std::move( trace ) ), m_temporal( std::move( temporal ) ), m_pyramid( std::move( pyramid ) )
        {
        }

        rhi::unique_pipeline m_guide;
        rhi::unique_pipeline m_trace;
        rhi::unique_pipeline m_temporal;
        render::depth_pyramid m_pyramid;
    };

    // 地形をたどる上の限り(全部の層の一番高い地面 + 樹冠の高さ)
    [[nodiscard]] float reflection_top( const terrain_layers& layers, float canopy_height ) noexcept;
}
