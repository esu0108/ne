#pragma once

// 組み込みの機能が共通に使う小さなツール(engine/src/render/features の中だけで読む)。
//   create_compute_pipelines(): compute のパイプラインをまとめて作る
//   bind_compute() / dispatch_pixels(): compute のパスの中身(パイプライン・定数・UAV を置いて発行する)
//   format_pipelines: パイプラインを、描く先の形式ごとに作って持つ

#include "ne/render/render_feature.h"

#include <array>
#include <concepts>
#include <initializer_list>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace ne::render::features
{
    // compute のパイプラインをまとめて作る(どれかが作れなければそのエラー)
    //     auto pipelines = create_compute_pipelines( context, "ne.a.cs", "ne.b.cs" );
    //     auto& [ a, b ] = *pipelines;
    template <std::convertible_to<std::string_view>... Shaders>
    result<std::array<rhi::unique_pipeline, sizeof...( Shaders )>> create_compute_pipelines( const feature_context& context,
                                                                                            const Shaders&... shaders )
    {
        std::array<rhi::unique_pipeline, sizeof...( Shaders )> pipelines;
        std::size_t index = 0;
        for( const std::string_view shader_name : { std::string_view( shaders )... } )
        {
            auto created = context.create_compute_pipeline( shader_name );
            if( !created )
            {
                return created.error();
            }
            pipelines[ index++ ] = std::move( created ).value();
        }
        return pipelines;
    }

    // compute のパスの始め: パイプライン、ルート定数、UAV(u0 から)を置く。続けて dispatch する
    template <class Constants>
    rhi::command_context& bind_compute( rg_context& context, rhi::pipeline_handle pipeline, const Constants& constants,
                                        std::span<const rhi::unordered_access_view> uavs )
    {
        rhi::command_context& commands = context.commands();
        commands.set_pipeline( pipeline );
        commands.set_constants( constants );
        commands.set_unordered_access( uavs );
        return commands;
    }

    template <class Constants>
    rhi::command_context& bind_compute( rg_context& context, rhi::pipeline_handle pipeline, const Constants& constants,
                                        std::initializer_list<rhi::unordered_access_view> uavs )
    {
        return bind_compute( context, pipeline, constants, std::span( uavs.begin(), uavs.size() ) );
    }

    // width × height のピクセルを、1 辺 group のグループで覆って発行する
    inline void dispatch_pixels( rhi::command_context& commands, u32 width, u32 height, u32 group )
    {
        commands.dispatch( rhi::group_count( width, group ), rhi::group_count( height, group ) );
    }

    // パイプラインを、描く先(色のターゲット 1 枚)の形式ごとに作って持つ。形式のほかは base のとおり
    // (バックバッファの形式が SDR と HDR を行き来しても、前に作ったものを使い続けられるように残す)
    class format_pipelines
    {
    public:
        format_pipelines( rhi::device& device, graphics_shaders shaders, const rhi::graphics_pipeline_desc& base )
            : m_device( device ), m_shaders( std::move( shaders ) ), m_base( base )
        {
        }

        // 形式 format のパイプライン。作れなければ graph にエラーを記録して、無効なハンドルを返す
        rhi::pipeline_handle get( render_graph& graph, rhi::format format )
        {
            for( const auto& [ f, pipeline ] : m_pipelines )
            {
                if( f == format )
                {
                    return pipeline.get();
                }
            }
            rhi::graphics_pipeline_desc desc = m_base;
            desc.render_target_formats = { format };
            auto created = m_shaders.create_pipeline( m_device, desc );
            if( !created )
            {
                graph.error( created.error().message );
                return {};
            }
            return m_pipelines.emplace_back( format, std::move( created ).value() ).second.get();
        }

    private:
        rhi::device& m_device;
        graphics_shaders m_shaders;
        rhi::graphics_pipeline_desc m_base;   // debug_name は文字列リテラル
        std::vector<std::pair<rhi::format, rhi::unique_pipeline>> m_pipelines;
    };
}
