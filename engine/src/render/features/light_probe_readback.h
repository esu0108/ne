#pragma once

// ne.light_probes の読み戻し: 置いているブリックの値(light_probe_readback)と、全体のベイク(light_probe_bake)の終わったブリックを
// 読み戻し用のバッファへコピー、frames_in_flight フレーム後に受け取って view_outputs に出す
// (light_probe_snapshots と light_probe_bake_results。全体のベイクの 1 巡目の値と外したブリックの値は planner に返す)

#include "ne/render/light_probe_planner.h"
#include "ne/render/render_feature.h"

#include <array>
#include <vector>

namespace ne::render::features
{
    class light_probe_readback_queue
    {
    public:
        explicit light_probe_readback_queue( rhi::device& device ) : m_device( device ) {}

        // フレームの初めに呼ぶ: このフレームの読み戻し用のバッファに frames_in_flight フレーム前にコピーしたものを受け取る
        void collect( light_probe_planner& planner );
        // 読み戻すパス: request があれば置いているブリック、全体のベイクがあればこのフレームに終わったブリック、外したブリック(evictions())
        void add_pass( render_graph& graph, rg_buffer probes, const light_probe_planner& planner, u64 request );
        // 全体のベイクが終わった(失敗した)が、このフレームは描かない(ボリュームが無い)ときに、結果だけを出す
        void report_bake_without_pass( const light_probe_planner& planner );
        // 受け取ったものを出す
        void publish( view_outputs& outputs );

    private:
        struct pending_snapshot
        {
            light_probe_snapshot snapshot;   // ブリックの probes はまだ空
            std::vector<u64> offsets;        // ブリックごとの読み戻し用のバッファの中の先頭
        };

        struct pending_bake
        {
            light_probe_bake_result baked;   // ブリックの probes はまだ空
            std::vector<u64> offsets;
            std::vector<bool> final;         // ブリックごとに最後の値か(false なら planner に返す 1 巡目の値)
        };

        struct pending_eviction
        {
            u64 key = 0;
            u32 brick = 0;
            u64 offset = 0;
        };

        // フレームごと(frame_number() % frames_in_flight)の読み戻し
        struct readback_slot
        {
            rhi::unique_buffer buffer;
            u64 size = 0;
            std::vector<pending_snapshot> snapshots;
            std::vector<pending_bake> bakes;
            std::vector<pending_eviction> evictions;

            bool empty() const noexcept { return snapshots.empty() && bakes.empty() && evictions.empty(); }
            void clear() noexcept
            {
                snapshots.clear();
                bakes.clear();
                evictions.clear();
            }
        };

        readback_slot& current() noexcept;

        rhi::device& m_device;
        std::array<readback_slot, rhi::frames_in_flight> m_slots;
        std::vector<light_probe_snapshot> m_snapshots;   // 次の publish() で出す
        std::vector<light_probe_bake_result> m_bakes;
    };
}
