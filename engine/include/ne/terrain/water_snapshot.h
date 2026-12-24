#pragma once

// 水の計算(gpu_shallow_water)の水深のスナップショット(CPU)。ゲームの判定(物を置けるか、歩いて渡れるかなど)が読む。
// - 作った後は変えない(新しいスナップショットは別のオブジェクト。water_snapshot_builder で作る)。描画スレッドで作り、
//   terrain_module がゲームスレッドへ渡す。
// - タイル(water_tiles::tile × tile)ごとに水深を持つ。水の無いタイル(持っていない・全部 wet_depth より浅い)は持たない。
//   変わったタイルだけを入れ替え、変わらないタイルは前のスナップショットと共有する。
// - 水面を保つサンプル(海)は水深を持たない(fixed_level まで水。地面は呼ぶ側の height_field から)

#include "ne/core/types.h"
#include "ne/terrain/water_tiles.h"

#include <memory>
#include <vector>

namespace ne::terrain
{
    // スナップショットの作り方(gpu_shallow_water::snapshot_settings())
    struct water_snapshot_settings
    {
        u32 interval = 30;     // 読み戻す間隔(フレーム。0 なら作らない)
        u32 capacity = 2048;   // 1 回に読み戻すタイルの上限(残りは次の回)
    };

    class water_snapshot
    {
    public:
        static constexpr u32 tile = water_tiles::tile;
        using tile_depths = std::vector<float>;   // tile × tile(z が先の行、x が先)

        u32 samples_x() const noexcept { return m_samples_x; }
        u32 samples_z() const noexcept { return m_samples_z; }
        u32 tiles_x() const noexcept { return m_tiles_x; }
        u32 tile_count() const noexcept { return static_cast<u32>( m_tiles.size() ); }
        float wet_depth() const noexcept { return m_wet_depth; }
        u64 version() const noexcept { return m_version; }

        // サンプルの水深(メートル。範囲の外・海は 0)
        float depth( u32 x, u32 z ) const noexcept;
        // 海(水面を保つサンプル)か
        bool fixed( u32 x, u32 z ) const noexcept;
        float fixed_level() const noexcept { return m_fixed_level; }
        // サンプルの水面(ground はそのサンプルの地面)。水が無ければ ground(no_water ではない)
        float level( u32 x, u32 z, float ground ) const noexcept;
        // 水の中か(水深が wet_depth 以上か、海で地面が水面より低い)
        bool wet( u32 x, u32 z, float ground ) const noexcept;
        // タイルの水深(水が無ければ nullptr)
        const std::shared_ptr<const tile_depths>& tile_at( u32 t ) const noexcept { return m_tiles[ t ]; }

    private:
        friend class water_snapshot_builder;

        u32 m_samples_x = 0;
        u32 m_samples_z = 0;
        u32 m_tiles_x = 0;
        float m_wet_depth = 0.01f;
        u64 m_version = 0;
        std::vector<std::shared_ptr<const tile_depths>> m_tiles;
        std::shared_ptr<const std::vector<u32>> m_fixed;   // 1 ビットずつ(x が先)。無ければ海は無い
        float m_fixed_level = 0.0f;
    };

    // スナップショットを作る: 前のスナップショットのタイルを共有して始め(無ければ水の無いスナップショット)、変わったタイルだけを入れ替える
    class water_snapshot_builder
    {
    public:
        water_snapshot_builder( u32 samples_x, u32 samples_z, float wet_depth, const water_snapshot* previous = nullptr );

        // タイルの水深(tile × tile)。全部が wet_depth より浅ければ水の無いタイルにする
        void set_tile( u32 t, std::vector<float> depths );
        void clear_tile( u32 t );
        void set_fixed( std::shared_ptr<const std::vector<u32>> bits, float level );
        std::shared_ptr<const water_snapshot> finish( u64 version );

    private:
        std::shared_ptr<water_snapshot> m_snapshot;
    };
}
