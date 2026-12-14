#pragma once

// ボリュームの全体のベイク(light_probe_planner::full_bake())。カメラによらずボリュームのすべてのブリックを置いてベイクし、終わったブリックを読み戻しに出す。
// ボリュームがスロットの bake_slot_ratio に入れば全部を同時に置き、入らなければ組に分ける: 1 巡目は bounces の 1 回目までをベイクして
// 読み戻し(deliver() で返してもらい、粗い代わりを作り直す)、2 巡目にその値から残りの bounces をベイクする

#include "render/light_probes/volume_state.h"

namespace ne::render::light_probe_detail
{
    class bake_job
    {
    public:
        bake_job( u64 request, u64 key ) : m_status{ .request = request, .key = key } {}

        const light_probe_bake_status& status() const noexcept { return m_status; }
        bool finished() const noexcept { return m_status.finished; }
        void fail() noexcept;

        // このフレームにカメラによらず置くブリック(ボリュームの番号、ブリック。小さい順)。slots は全体のベイクが使えるスロットの数。
        // ボリュームが無くなった・作り直したら失敗にする(まだボリュームが無ければ待つ)
        std::vector<std::pair<u32, u32>> fill( std::span<const volume_state> volumes, u32 slot_count );
        // 置いたブリックにマークを付け、2 巡目のブリックは 1 巡目の値から始める(待機のスロットから戻したものはスロットの値から)
        void attach( std::span<volume_state> volumes, std::span<const std::pair<u32, u32>> forced, const light_probe_settings& settings );
        // ベイクのマークを付け終えた後: 組に分けた 1 巡目は bounces の 1 回目まで(残りは 2 巡目)
        void limit( std::span<volume_state> volumes ) const;
        // 終わったブリックを out に出す
        void report( std::span<volume_state> volumes, const light_probe_settings& settings, std::vector<light_probe_bake_brick>& out );
        // 1 巡目の値を受け取る(このベイクの 1 巡目のものでなければ false)
        bool deliver( u64 request, u64 key, u32 brick, std::span<const std::byte> probes );

    private:
        light_probe_bake_status m_status;
        u64 m_generation = 0;
        bool m_started = false;
        bool m_batched = false;          // 組に分ける
        u32 m_round = 1;                 // 組に分けるとき: 1 巡目(bounces の 1 回目まで)か 2 巡目
        u32 m_next = 0;                  // 1 巡目: 次に置くブリックの番号。2 巡目: m_second の中の位置
        std::vector<u32> m_batch;        // 今置いている組
        std::vector<u32> m_second;       // 2 巡目のブリック(番号の小さい順)
        std::map<u32, std::vector<std::byte>> m_first_round;   // 返ってきた 1 巡目の値
        u32 m_awaiting = 0;              // 返ってきていない 1 巡目の値

        u32 round_end() const noexcept { return m_round == 1 ? m_status.total : static_cast<u32>( m_second.size() ); }
    };
}
