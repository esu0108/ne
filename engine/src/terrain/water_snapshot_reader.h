#pragma once

// gpu_shallow_water の水深のスナップショット(water_snapshot)を作る: 前に読み戻してから計算したタイルと新しく持ったタイル(dirty)の水深だけを
// interval フレームごとに読み戻し、frames_in_flight フレーム後に、前のスナップショットのタイルを共有した新しいスナップショットを作る。
// 手放したタイル(released)は水を無くす。読み戻す間に枠を貸し直したタイルは捨てて、次の回に読み戻す

#include "ne/core/types.h"
#include "ne/render/render_graph.h"
#include "ne/rhi/unique_handle.h"
#include "ne/terrain/water_snapshot.h"
#include "ne/terrain/water_tiles.h"

#include <memory>
#include <vector>

namespace ne::rhi
{
    class device;
}

namespace ne::terrain
{
    class water_snapshot_reader
    {
    public:
        water_snapshot_reader( rhi::device& device, u32 tile_count, float wet_depth );

        water_snapshot_settings& settings() noexcept { return m_settings; }
        const std::shared_ptr<const water_snapshot>& snapshot() const noexcept { return m_snapshot; }

        void mark_dirty( u32 t ) noexcept { m_dirty[ t ] = 1; }
        void mark_released( u32 t ) noexcept
        {
            m_released[ t ] = 1;
            m_dirty[ t ] = 0;
        }
        // 水を全部入れ替えた(次のスナップショットは空から。読み戻している分は捨てる)
        void reset();
        void set_fixed( std::shared_ptr<const std::vector<u32>> bits, float level );

        // フレームの始め: 読み戻した水深でスナップショットを作る(GPU がそのフレームを終えた後)
        void collect( const water_tiles& tiles );
        // このフレームに読み戻すか(間隔ごと、前の分を作った後)。読み戻すものが無く手放したタイルだけなら、すぐスナップショットを作って false
        bool plan( const water_tiles& tiles );
        // plan() が true のとき: 選んだタイルの水深(depth は枠ごとの水深のバッファ)を読み戻すパスを足す
        void add_pass( render::render_graph& graph, render::rg_buffer depth );

    private:
        void publish( const water_tiles& tiles, const std::byte* data );

        rhi::device& m_device;
        float m_wet_depth = 0.01f;
        water_snapshot_settings m_settings;
        std::shared_ptr<const water_snapshot> m_snapshot;
        std::shared_ptr<const std::vector<u32>> m_fixed;
        float m_fixed_level = 0.0f;
        std::vector<u8> m_dirty;      // タイルごと: 読み戻す
        std::vector<u8> m_released;   // タイルごと: スナップショットで水を無くす
        bool m_reset = true;
        rhi::unique_buffer m_buffer;  // 読み戻す水深(capacity × タイルのサンプル)
        u32 m_capacity = 0;
        bool m_pending = false;
        bool m_started = false;
        u64 m_frame = 0;
        std::vector<u32> m_tiles;        // 読み戻したタイル
        std::vector<u32> m_slots;        // その枠
        std::vector<u32> m_generations;  // 枠を貸した回数
        u64 m_version = 0;
    };
}
