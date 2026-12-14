#pragma once

// ne.lightmaps のベイクの進み(GPU によらない部分)。ページごとに ラスター → トレース(見本を数フレームに分ける)→ 最終処理
// (平均・ノイズ除去・埋める・読み戻しのコピー)→ 読み戻しを待つ、を繰り返す

#include "ne/core/types.h"

namespace ne::render::lightmaps
{
    class bake_job
    {
    public:
        enum class stage : u8
        {
            raster,
            trace,
            finish,
            wait_readback,
            done,
        };

        // このフレームにすること
        struct step
        {
            stage kind = stage::done;
            u32 page = 0;
            u32 first_sample = 0;   // trace: これまでの見本の数
            u32 samples = 0;        // trace: このフレームの見本の数
        };

        bake_job( u32 pages, u32 samples, u32 samples_per_frame ) noexcept;

        step next() const noexcept;
        // next() のパスを足した
        void advance() noexcept;
        // 読み戻したページを受け取った
        void page_read() noexcept;

        bool done() const noexcept { return m_stage == stage::done; }
        u32 page() const noexcept { return m_page; }
        u32 page_count() const noexcept { return m_page_count; }
        u32 sample_count() const noexcept { return m_samples; }
        float progress() const noexcept;   // 0〜1

    private:
        u32 m_page_count;
        u32 m_samples;
        u32 m_samples_per_frame;
        u32 m_page = 0;
        u32 m_traced = 0;
        stage m_stage = stage::raster;
    };
}
