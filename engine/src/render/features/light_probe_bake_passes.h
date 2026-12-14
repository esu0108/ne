#pragma once

// ne.light_probes のベイクのパス。2 つのしかたがあり、どちらも射影(light_probe_project.hlsl)がプローブの周りの区画
// (キューブの 6 面 × 16²)から照度と距離のマップ・状態・ずれ(再配置)を書く:
//   ラスター: 6 面 × プローブをまとめて 1 回でカリング(light_probes.cull_*。静的な物だけ。LOD はプローブの位置から。
//             プローブは再配置で動いているので、錐台は少し広げる)→ 面ごとに色(RGBA16F。裏面はアルファ 0)と深度のアトラスの区画へ
//             描く(light_probes.capture。light_probe_capture.hlsl。太陽の影はベイク専用の影のマップ)→ light_probes.project
//   レイ(DXR 1.1。scene_tlas があるとき): 区画ごとにレイを TLAS に飛ばしてまとめる(light_probes.trace。light_probe_trace.hlsl。
//             太陽の影は影のレイ)→ light_probes.project(まとめた区画を読む)
// プローブの位置は格子の点 + プローブのバッファのずれ

#include "render/features/light_probe_shadow.h"

#include <span>

namespace ne::render::features
{
    class light_probe_bake_passes
    {
    public:
        static constexpr rhi::format capture_format = rhi::format::r16g16b16a16_float;

        // ラスターのベイクで読むもの
        struct raster_inputs
        {
            light_probe_shadow_map::binding shadow;   // ベイク専用の影のマップ(map が無ければ影なし)
            u32 face_size = 32;
        };

        // レイのベイクで読むもの
        struct ray_inputs
        {
            rg_acceleration_structure tlas;   // スロット scene_tlas
            u32 rays_per_block = 1;
            u32 frame = 0;                    // 区画の中の向きを散らす
        };

        // trace / project_rays はレイのベイクのパイプライン(DXR 1.1 に対応していなければ無い)
        light_probe_bake_passes( rhi::unique_pipeline capture, rhi::unique_pipeline project_pipeline, rhi::unique_pipeline trace, rhi::unique_pipeline project_rays )
            : m_capture( std::move( capture ) ), m_project( std::move( project_pipeline ) ), m_trace( std::move( trace ) ), m_project_rays( std::move( project_rays ) )
        {
        }

        bool can_trace() const noexcept { return static_cast<bool>( m_trace ) && static_cast<bool>( m_project_rays ); }

        // updates(空でない。shader::max_light_probe_updates まで)をベイクするパスを足し、書いた probes を返す。index は索引
        // (スロット light_probe_index)
        rg_buffer add_raster( render_graph& graph, const render_view& view, const scene_source& source, std::span<const light_probe_update> updates,
                              rg_buffer index, rg_buffer probes, const raster_inputs& in ) const;
        rg_buffer add_traced( render_graph& graph, const render_view& view, const scene_source& source, std::span<const light_probe_update> updates,
                              rg_buffer index, rg_buffer probes, const ray_inputs& in ) const;

    private:
        struct capture_targets
        {
            rg_texture color;
            rg_texture depth;
        };

        capture_targets add_capture( render_graph& graph, const render_view& view, const scene_source& source, std::span<const light_probe_update> updates,
                                     rg_buffer index, rg_buffer probes, const raster_inputs& in ) const;
        rg_buffer add_trace( render_graph& graph, const render_view& view, const scene_source& source, std::span<const light_probe_update> updates,
                             rg_buffer index, rg_buffer probes, const ray_inputs& in ) const;
        // 射影: キャプチャのアトラスから / レイのベイクがまとめた区画から
        rg_buffer add_capture_project( render_graph& graph, const render_view& view, std::span<const light_probe_update> updates,
                                       const capture_targets& targets, rg_buffer probes, u32 face_size ) const;
        rg_buffer add_rays_project( render_graph& graph, const render_view& view, std::span<const light_probe_update> updates, rg_buffer traced,
                                    rg_buffer probes ) const;

        rhi::unique_pipeline m_capture;
        rhi::unique_pipeline m_project;
        rhi::unique_pipeline m_trace;
        rhi::unique_pipeline m_project_rays;
    };
}
