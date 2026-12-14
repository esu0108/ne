#pragma once

// 描画スレッドで、ゲームスレッド(エディタ)からのパイプラインの頼みに応える(application.cpp の frame_loop が使う):
// - 作り直し(frame_packet::pipeline_rebuilds)とパラメータの変更(pipeline_parameters)を掛ける。掛けたパイプラインのバージョン(revision())を
//   進める(そのパイプラインのテクスチャのビューは、そのとき描いていなくても、次に出てきたときに描き直す)
// - レポートの頼み(pipeline_query): 測らない頼みはそのフレームに、測る頼みは gpu_measurement で中央値のフレームがそろってから
//   pipeline_report を作る。作ったレポートは take_reports() で受け取り、ゲームスレッドへ渡す
//
//   control.apply_rebuilds( packet );
//   control.apply_parameters( packet );   // 描かないフレームでも
//   control.begin( packet );              // 測る頼みを始める(前のものは置き換える)
//   ... 描く(measuring() の間は、そのパイプラインのビューも描く) ...
//   control.finish( packet, drew, drawn_pipelines );
//   for( pipeline_report& r : control.take_reports() ) { ... }

#include "ne/app/application.h"

#include "gpu_measurement.h"

#include <optional>
#include <span>
#include <vector>

namespace ne::app
{
    class pipeline_control final : non_copyable
    {
    public:
        explicit pipeline_control( runtime& rt );

        void apply_rebuilds( const frame_packet& packet );
        void apply_parameters( const frame_packet& packet );
        void begin( const frame_packet& packet );
        // drew: このフレームに描いた。drawn_pipelines: 描いたテクスチャのビューのパイプライン
        void finish( const frame_packet& packet, bool drew, std::span<const u32> drawn_pipelines );

        // パイプライン index(view_pipelines の番号か swap_chain_pipeline)のバージョン(作り直し・パラメータの変更のたびに 1 増える。初めは 0)
        u64 revision( u32 index ) const noexcept;

        bool measuring() const noexcept { return m_gpu.active(); }
        bool measuring( u32 pipeline ) const noexcept { return m_gpu.measuring( pipeline ); }
        std::vector<pipeline_report> take_reports();

    private:
        render::render_pipeline* pipeline_of( u32 index ) noexcept;
        const render::renderer* renderer_of( u32 index );
        void publish( const pipeline_request& request, bool measured, std::vector<render::rg_pass_timing>* timings = nullptr );
        void measure( std::span<const u32> drawn_pipelines );
        void changed( u32 index );
        std::optional<std::size_t> revision_slot( u32 index ) const noexcept;   // m_revisions の場所(無い番号なら無し)

        runtime& m_runtime;
        gpu_measurement m_gpu;
        std::vector<pipeline_report> m_reports;
        std::vector<u64> m_revisions;   // view_pipelines の番号の順、最後がスワップチェーン(パイプラインの数は変わらない)
    };
}
