#pragma once

// 深度のピラミッド(画面空間のレイの階層のマーチ。ne/interop/screen_trace.h): scene_depth と同じ大きさの深度から、level 1〜 を
// R32F の mip にしたテクスチャを作る(mip m が level m + 1。セルの中で一番手前の深度。reversed-Z なので最大)。
// ne.reflections と ne.terrain_water(水面の反射)が使う。一番奥の深度(最小)のピラミッドも作れる(物体が隠れているかを調べる。ne/occlusion.hlsli。ne.terrain_grass と ne.foliage)。
// シェーダーは depth_pyramid.hlsl

#include "ne/render/render_feature.h"

#include <string_view>

namespace ne::render
{
    class depth_pyramid
    {
    public:
        static result<depth_pyramid> create( const feature_context& context );

        // 幅 × 高さの段の数(level 1〜。テクスチャの mip の数。ne::shader::screen_trace::pyramid_levels())
        static u32 levels( u32 width, u32 height ) noexcept;

        // セルに残す深度
        enum class keep : u8
        {
            nearest,    // 一番手前(画面空間のレイのマーチ)
            farthest,   // 一番奥(物体が隠れているか)
        };

        // depth(D32 か R32F)のピラミッドを作るパスを足す(name はパスとテクスチャの名前)
        rg_texture add( render_graph& graph, rg_texture depth, std::string_view name, keep kept = keep::nearest ) const;

    private:
        explicit depth_pyramid( rhi::unique_pipeline pipeline ) : m_pipeline( std::move( pipeline ) ) {}

        rhi::unique_pipeline m_pipeline;
    };
}
