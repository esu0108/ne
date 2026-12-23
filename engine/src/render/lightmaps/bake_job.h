#pragma once

// ne.lightmaps のベイクの進み(GPU によらない部分)。ライトマップのページを順にベイクし、続けて照度のボリュームのプローブを
// probe_batches 回に分けてベイクする。1 つ(ページかプローブのまとまり)ごとに
//   ページ: ラスター → トレース(見本を数フレームに分ける)→ 最終処理(平均・ノイズ除去・埋める・読み戻しのコピー)→ 読み戻しを待つ
//   プローブ: 位置を送る → トレース → 読み戻しのコピー → 読み戻しを待つ
// を繰り返す

#include "ne/core/types.h"

namespace ne::render::lightmaps
{
    struct bake_job_desc
    {
        u32 pages = 0;
        u32 samples = 1;                   // ページのテクセルごとの見本の数
        u32 samples_per_frame = 1;
        u32 probe_batches = 0;
        u32 probe_samples = 1;             // プローブごとの見本の数
        u32 probe_samples_per_frame = 1;
    };

    class bake_job
    {
    public:
        enum class stage : u8
        {
            raster,   // ページ: 物をページに置く
            upload,   // プローブ: 位置を送る
            trace,
            finish,
            wait_readback,
            done,
        };

        // このフレームにすること
        struct step
        {
            stage kind = stage::done;
            u32 page = 0;           // ページの番号(probes ならプローブのまとまりの番号)
            bool probes = false;    // プローブのまとまり
            u32 first_sample = 0;   // trace: これまでの見本の数
            u32 samples = 0;        // trace: このフレームの見本の数
        };

        explicit bake_job( const bake_job_desc& desc ) noexcept;

        step next() const noexcept;
        // next() のパスを足した
        void advance() noexcept;
        // 読み戻したもの(ページかプローブのまとまり)を受け取った
        void page_read() noexcept;

        bool done() const noexcept { return m_stage == stage::done; }
        bool probes() const noexcept { return m_unit >= m_desc.pages; }   // 今はプローブのまとまり
        u32 page() const noexcept { return probes() ? m_desc.pages : m_unit; }   // ベイクしているページ(プローブなら pages)
        u32 batch() const noexcept { return probes() ? m_unit - m_desc.pages : 0; }
        u32 page_count() const noexcept { return m_desc.pages; }
        u32 sample_count() const noexcept { return probes() ? m_desc.probe_samples : m_desc.samples; }
        float progress() const noexcept;   // 0〜1

    private:
        u32 samples_per_frame() const noexcept { return probes() ? m_desc.probe_samples_per_frame : m_desc.samples_per_frame; }
        stage first_stage() const noexcept;

        bake_job_desc m_desc;
        u32 m_unit = 0;     // ページ、続けてプローブのまとまりの通しの番号
        u32 m_traced = 0;
        stage m_stage = stage::done;
    };
}
