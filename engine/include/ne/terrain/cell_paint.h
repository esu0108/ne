#pragma once

// 地形をマスごとに塗る(道・畑・区画など)。マスの格子(一辺 cell_size、原点 origin)の各マスに値を 1 つ持ち、0 は塗らない、
// 1 以上は terrain_material のレイヤーの番号 + 1(ne.terrain がそのマスをそのレイヤーだけで塗る。マスの縁ではっきり分かれる)。
// ゲームスレッドで書き換え、変わった行を記録する(app::terrain_module が描画へ送る)。
//
//     terrain::cell_paint& paint = rt.module<app::terrain_module>().cells();
//     paint = terrain::cell_paint( { .cells_x = 1250, .cells_z = 1250, .cell_size = 8.0f } );
//     paint.set( 10, 20, road_layer + 1 );

#include "ne/core/math.h"
#include "ne/core/types.h"

#include <span>
#include <vector>

namespace ne::terrain
{
    struct cell_paint_desc
    {
        u32 cells_x = 0;
        u32 cells_z = 0;
        float cell_size = 8.0f;              // メートル
        glm::vec2 origin = { 0.0f, 0.0f };   // マス (0, 0) の角(ワールドの x, z)
    };

    // 前に take_changes() してから変わったもの
    struct cell_paint_changes
    {
        bool reset = false;          // 作り直した(全部を送り直す)
        std::vector<u32> rows;       // 中身が変わった行(z。小さい順。reset なら空)

        bool empty() const noexcept { return !reset && rows.empty(); }
    };

    class cell_paint
    {
    public:
        cell_paint() = default;
        explicit cell_paint( const cell_paint_desc& paint_desc );

        const cell_paint_desc& desc() const noexcept { return m_desc; }
        bool empty() const noexcept { return m_values.empty(); }
        // 1 行のバイト数(4 の倍数。GPU のバッファの並びと同じ)
        u32 row_pitch() const noexcept { return m_row_pitch; }
        // 値(行ごとに row_pitch バイト。行の終わりの詰め物は 0)
        std::span<const u8> values() const noexcept { return m_values; }

        u8 get( u32 x, u32 z ) const noexcept;   // 範囲の外は 0
        void set( u32 x, u32 z, u8 value );      // 範囲の外は何もしない

        cell_paint_changes take_changes();

    private:
        cell_paint_desc m_desc;
        u32 m_row_pitch = 0;
        std::vector<u8> m_values;
        std::vector<u8> m_dirty;   // 行ごと
        std::vector<u32> m_dirty_rows;
        bool m_reset = false;
    };
}
