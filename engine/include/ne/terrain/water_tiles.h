#pragma once

// 浅水方程式で水を流すときの、タイルの持ち方(CPU 版 shallow_water と GPU 版 gpu_shallow_water で同じ)。
//
// - 地形のサンプルを tile × tile のタイルに分け、水のあるタイルとその周り 1 つだけを持つ(枠 = slot に入れる。枠の番号は使い回す)。
//   湧く所のあるタイルはいつも持つ。全部が水面を保つ所(海)のタイルは持たない。
// - 眠る: 起きているタイルの、ステップの結果(water_tile_status)の水深の変わる速さが sleep_rate より小さいまま sleep_after 秒たったら眠る。
//   起きているタイルの水深が wake_rate より速く変わると、周りのタイルを起こす。wake() でも起きる(地形を変えたとき)。
// - 計算はしない。計算する側が、ステップの前に keep_ring()・collect_awake() を呼び、ステップの後に結果を status() に入れて finish_step() を呼ぶ。

#include "ne/core/types.h"
#include "ne/terrain/height_field.h"

#include <span>
#include <utility>
#include <vector>

namespace ne::terrain
{
    // タイルの、前のステップの結果
    struct water_tile_status
    {
        bool wet = false;          // 水のあるサンプルがある
        float change = 0.0f;       // 水深の変わる速さの一番大きな値(m/s。浅い膜は数えない)
        float face_depth = 0.0f;   // 面の水深の一番大きな値(m。1 ステップの時間を決める)
        float max_depth = 0.0f;    // 水深の一番大きな値(m)
        float drain = 0.0f;        // 縁から流れ出た水の速さ(m³/s。眠っている間もこの速さで数える)
    };

    struct water_sleep_settings
    {
        float sleep_rate = 1e-4f;   // 水深の変わる速さ(m/s)がこれより小さいまま
        float sleep_after = 10.0f;  // この時間(秒)たったら眠る
        float wake_rate = 1e-3f;    // 起きているタイルの水深がこれより速く変わったら周りを起こす(m/s)
    };

    class water_tiles
    {
    public:
        static constexpr u32 tile = 32;   // タイルの一辺(サンプル)
        static constexpr u32 no_slot = ~0u;

        water_tiles() = default;
        water_tiles( u32 sample_count_x, u32 sample_count_z );

        u32 samples_x() const noexcept { return m_samples_x; }
        u32 samples_z() const noexcept { return m_samples_z; }
        u32 tiles_x() const noexcept { return m_tiles_x; }
        u32 tiles_z() const noexcept { return m_tiles_z; }
        u32 tile_count() const noexcept { return m_tiles_x * m_tiles_z; }
        u32 tile_of( u32 x, u32 z ) const noexcept { return ( z / tile ) * m_tiles_x + x / tile; }

        // タイルの枠(持っていなければ no_slot)。表はタイルの番号ごと(GPU へ送る)
        u32 slot( u32 t ) const noexcept { return m_slot[ t ]; }
        u32 slot_at( u32 x, u32 z ) const noexcept { return m_slot[ tile_of( x, z ) ]; }
        std::span<const u32> slots() const noexcept { return m_slot; }
        u32 slot_capacity() const noexcept { return static_cast<u32>( m_status.size() ); }   // 使ったことのある枠の数(枠の番号はこれ未満)

        std::span<const u32> live() const noexcept { return m_live; }     // 持っているタイル(番号の昇順)
        u64 live_version() const noexcept { return m_live_version; }       // 持っているタイルが変わるたびに増える
        std::span<const u32> awake() const noexcept { return m_awake; }   // そのうち起きているタイル(collect_awake() で作る)
        u32 awake_count() const noexcept;

        // いつも持つタイル(湧く所のあるタイル)。持っているタイルは全部起こす
        void set_kept( std::vector<u32> tiles );
        // 持たないタイル(全部が海。0 でないもの。tile_count() 個か空)。持っていれば手放す
        void set_excluded( std::vector<u8> excluded );

        // タイルを持つ(持っていれば今の枠)。新しく持ったときは fresh に true
        u32 take( u32 t, bool* fresh = nullptr );
        void release( u32 t );
        void clear();
        // 前に呼んでから手放したタイル(GPU 版が水面を乾いた形に書き直す)
        std::vector<u32> take_released() { return std::exchange( m_released, {} ); }

        // 水のあるタイル(status().wet)と kept の周り radius 個を持ち、ほかを手放す。新しく持ったタイルを返す(計算する側が水の無い状態にする)
        std::vector<u32> keep_ring( u32 radius = 1 );
        void collect_awake();

        water_tile_status& status( u32 index ) noexcept { return m_status[ index ]; }
        const water_tile_status& status( u32 index ) const noexcept { return m_status[ index ]; }
        bool asleep( u32 index ) const noexcept { return m_sleep[ index ].asleep; }
        // 枠を貸した回数(枠を使い回したかを見分ける。読み戻した結果が、今そのタイルを持っている枠のものか)
        u32 generation( u32 index ) const noexcept { return m_generation[ index ]; }
        // 枠を起こした回数(遅れて読み戻した結果が、起こす前のステップのものかを見分ける。起こす前の結果では眠らせない)
        u32 wakes( u32 index ) const noexcept { return m_sleep[ index ].wakes; }
        double sleeping_drain() const noexcept;   // 眠っているタイルの縁から流れ出る速さの合計(m³/s)

        // rect(サンプル)にかかるタイルとその周り 1 つを起こす
        void wake( sample_rect rect );
        void wake_all();
        // ステップ(dt 秒)の結果を status() に入れた後: 水深が速く変わったタイルの周りを起こし、落ち着いたタイルを眠らせる
        void finish_step( float dt, const water_sleep_settings& settings ) { finish_step( dt, settings, m_awake ); }
        // 結果が tiles(そのとき起きていたタイル)のもののとき(GPU 版は数フレーム前の結果を読む)
        void finish_step( float dt, const water_sleep_settings& settings, std::span<const u32> tiles );

    private:
        struct sleep_state
        {
            bool asleep = false;
            float calm = 0.0f;
            u32 wakes = 0;   // 水深の変わる速さが sleep_rate より小さい間の時間(秒)
        };

        void wake_tile( u32 t );

        u32 m_samples_x = 0;
        u32 m_samples_z = 0;
        u32 m_tiles_x = 0;
        u32 m_tiles_z = 0;
        std::vector<u32> m_slot;                // タイル → 枠
        std::vector<water_tile_status> m_status;   // 枠ごと
        std::vector<sleep_state> m_sleep;       // 枠ごと
        std::vector<u32> m_generation;          // 枠ごと
        std::vector<u32> m_free;
        std::vector<u32> m_live;
        std::vector<u32> m_awake;
        std::vector<u32> m_kept;
        std::vector<u32> m_released;
        u64 m_live_version = 0;
        std::vector<u8> m_excluded;
    };
}
