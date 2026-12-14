#pragma once

// GPU の時間を測る頼み(pipeline_request::measure)の進み(app::run() の描画スレッドが使う)。
//
// - start(): 測り始める(前の頼みは置き換える)。without_vsync ならスワップチェーンの垂直同期を切る(置き換えても初めの設定を覚えたまま)
// - 測っている間、そのパイプラインのビューを毎フレーム描く(measuring( pipeline ))。描いたら drawn() に、そのビューの読み戻した時間を渡す
// - 読み戻せる時間は frames_in_flight + 1 フレーム前のもの。初めの warmup フレームも捨て、samples フレーム集めたら、トータル
//   (render::frame_span_ms)が中央値のフレームの時間を返して終わる(垂直同期を戻す)
// - そのビューを描かなかったフレーム(パネルが隠れている)は skipped() に。max_skipped フレーム続いたらやめて頼みを返す
//   (測れなかった。測っている間だけ数えるので、描く先が見えればまた数え直す)
// - cancel(): やめる(パイプラインが無くなった)。垂直同期を戻す

#include "ne/app/application.h"
#include "ne/render/render_graph.h"
#include "ne/rhi/swap_chain.h"

#include <optional>
#include <span>
#include <vector>

namespace ne::app
{
    struct gpu_measurement_desc
    {
        u32 samples = 8;
        u32 warmup = 2;
        bool without_vsync = true;
        u32 max_skipped = 30;   // そのビューを描かないフレームがこれだけ続いたらやめる
    };

    class gpu_measurement final : non_copyable
    {
    public:
        explicit gpu_measurement( const gpu_measurement_desc& desc );

        struct result
        {
            pipeline_request request;
            std::vector<render::rg_pass_timing> timings;   // 中央値のフレーム
        };

        void start( const pipeline_request& request, rhi::swap_chain& swap );
        bool active() const noexcept { return m_request.has_value(); }
        bool measuring( u32 pipeline_index ) const noexcept { return m_request && m_request->pipeline == pipeline_index; }
        u32 pipeline() const noexcept { return m_request ? m_request->pipeline : 0; }
        std::optional<result> drawn( std::span<const render::rg_pass_timing> timings );
        std::optional<pipeline_request> skipped();   // やめたらその頼み
        void cancel();

    private:
        void finish();

        gpu_measurement_desc m_desc;
        std::optional<pipeline_request> m_request;
        u32 m_drawn = 0;
        u32 m_skipped = 0;   // 続けて描かなかったフレーム
        std::vector<std::vector<render::rg_pass_timing>> m_samples;
        rhi::swap_chain* m_swap = nullptr;    // 垂直同期を切ったもの
        std::optional<bool> m_vsync_before;   // 切る前の設定
    };
}
