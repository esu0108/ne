#pragma once

// 地形の高さ(ハイトマップ)。格子のセルの角ごとに地面の高さと水面の高さ(メートル)を持つ。ゲームスレッドで作って書き換え、
// 変わった所をタイル(tile_cells × tile_cells のセル)ごとに記録する(描画への転送と、LOD の境界の更新が読む)。
//
//     terrain::height_field field( { .cells_x = 5120, .cells_z = 5120, .spacing = 2.0f } );   // 10 km 四方、2 m 間隔
//     field.modify( { 0, 0, field.samples_x(), field.samples_z() }, []( u32 x, u32 z, float& h ) { h = noise( x, z ); } );
//     const float y = field.height_at( { 1234.5f, 678.9f } );
//
// - 座標: サンプル (x, z) のワールドの位置は origin + ( x, z ) × spacing(高さが Y)。セルの数 + 1 がサンプルの数
// - 範囲の外を聞いたときは、端のサンプルの値を使う
// - 水: 海・湖・川の水面の高さ。水面が地面より高いサンプルが水の中(それ以外は水が無い。水の無い所は no_water でよい)。
//   書き込むのは水の中のサンプルだけでよい。岸の作り方はエンジンが決める(下の「描く水面」)
// - 描く水面 surface(): 書いた水面から作る、どのサンプルにも値のある水面。水の中は書いた水面のまま、水の外は
//   一番近い水の中のサンプルの水面を、地面の下へ沈めながら shore_settings::range まで延ばす(その先は地面の max_depth 下)。
//   描画(ne.terrain_water・水辺のレイヤー)と water_at() はこれをそのまま双線形で読む。水面と地面の交わりが岸の線になり、
//   サンプルの格子の段々が出ない。地面か水面を書き換えると、その周り range までを作り直す

#include "ne/core/math.h"
#include "ne/core/types.h"

#include <limits>
#include <span>
#include <vector>

namespace ne::terrain
{
    // 変更を記録し、描画が転送する単位(セル)。LOD の一番細かいノードの大きさと同じ
    inline constexpr u32 tile_cells = 32;

    // 水が無いことを書くときの水面の高さ(地面より低ければどの値でも水は無い)
    inline constexpr float no_water = std::numeric_limits<float>::lowest();

    // サンプルの長方形 [x0, x1) × [z0, z1)
    struct sample_rect
    {
        u32 x0 = 0;
        u32 z0 = 0;
        u32 x1 = 0;
        u32 z1 = 0;

        bool empty() const noexcept { return x1 <= x0 || z1 <= z0; }
    };

    // 描く水面の岸の作り方
    struct shore_settings
    {
        float range = 24.0f;       // 水の中のサンプルからこの距離(メートル)まで、水面を地面の下へ延ばす
        float min_depth = 0.5f;    // 岸のすぐ外で、水面を地面のこれだけ下にする(水面と地面が重ならない)
        float max_depth = 4.0f;    // range の所とその先で、水面を地面のこれだけ下にする(水辺のレイヤーの shore_height はこれより小さく)
    };

    // 描く水面を作る(height_field が使う。粗い格子で地形を作るときにも使える)。ground・water・out は samples_x × samples_z 個(x が先)。
    // rect の中の out だけを書く(読むのは rect の周り range まで)
    void shape_water( std::span<const float> ground, std::span<const float> water, std::span<float> out, u32 samples_x, u32 samples_z,
                      float spacing, const shore_settings& settings, sample_rect rect );

    struct height_field_desc
    {
        u32 cells_x = 0;
        u32 cells_z = 0;
        float spacing = 2.0f;            // サンプルの間隔(メートル)
        glm::vec2 origin = { 0.0f, 0.0f };   // サンプル (0, 0) のワールドの位置(x, z)
        shore_settings shore;
    };

    // 前に take_changes() してから変わったもの
    struct height_field_changes
    {
        bool reset = false;        // 作り直した(大きさが変わったかもしれない。全部を送り直す)
        std::vector<u32> tiles;    // 中身が変わったタイルの番号(tile_x + tile_z × tiles_x()。reset なら空)

        bool empty() const noexcept { return !reset && tiles.empty(); }
    };

    class height_field
    {
    public:
        height_field() = default;
        explicit height_field( const height_field_desc& field_desc, float initial_height = 0.0f );

        const height_field_desc& desc() const noexcept { return m_desc; }
        u32 cells_x() const noexcept { return m_desc.cells_x; }
        u32 cells_z() const noexcept { return m_desc.cells_z; }
        u32 samples_x() const noexcept { return m_desc.cells_x + 1; }
        u32 samples_z() const noexcept { return m_desc.cells_z + 1; }
        float spacing() const noexcept { return m_desc.spacing; }
        glm::vec2 origin() const noexcept { return m_desc.origin; }
        glm::vec2 size() const noexcept;   // メートル(x, z)
        bool empty() const noexcept { return m_heights.empty(); }

        // タイルの数(端のタイルは tile_cells より小さいことがある)
        u32 tiles_x() const noexcept;
        u32 tiles_z() const noexcept;
        sample_rect tile_samples( u32 tile ) const noexcept;   // タイルが覆うサンプル(両端を含む: tile_cells + 1 個)

        // サンプル。並びは x が先(index = x + z × samples_x())
        std::span<const float> heights() const noexcept { return m_heights; }
        float sample( u32 x, u32 z ) const noexcept;   // 範囲の外は端の値
        // 書いた水面(並びは heights() と同じ)
        std::span<const float> water() const noexcept { return m_water; }
        float water_sample( u32 x, u32 z ) const noexcept;
        bool wet( u32 x, u32 z ) const noexcept { return water_sample( x, z ) > sample( x, z ); }
        // 描く水面(どのサンプルにも値がある。水の外は地面の下)
        std::span<const float> surface() const noexcept { return m_surface; }
        float surface_sample( u32 x, u32 z ) const noexcept;
        // ワールドの位置の描く水面の高さ(双線形。地面より低ければ水は無い)と、水の深さ(水面 − 地面。水が無ければ 0)
        float water_at( glm::vec2 world_xz ) const noexcept;
        float water_depth_at( glm::vec2 world_xz ) const noexcept;

        // ワールドの位置 (x, z) の高さ(サンプルの間は双線形)と法線
        float height_at( glm::vec2 world_xz ) const noexcept;
        glm::vec3 normal_at( glm::vec2 world_xz ) const noexcept;
        // ワールドの位置 → サンプルの座標(小数。範囲に収めない)
        glm::vec2 to_sample( glm::vec2 world_xz ) const noexcept;
        glm::vec2 to_world( glm::vec2 sample_xz ) const noexcept;

        // 書き換える。fn( x, z, height& ) を範囲のサンプルごとに呼び、変わったタイルを記録する
        template <class Fn>
        void modify( sample_rect rect, Fn&& fn )
        {
            rect = clip( rect );
            if( rect.empty() )
            {
                return;
            }
            for( u32 z = rect.z0; z < rect.z1; ++z )
            {
                float* row = m_heights.data() + std::size_t( z ) * samples_x();
                for( u32 x = rect.x0; x < rect.x1; ++x )
                {
                    fn( x, z, row[ x ] );
                }
            }
            mark( rect );
        }

        // 水面を書き換える。fn( x, z, water& )
        template <class Fn>
        void modify_water( sample_rect rect, Fn&& fn )
        {
            rect = clip( rect );
            if( rect.empty() )
            {
                return;
            }
            for( u32 z = rect.z0; z < rect.z1; ++z )
            {
                float* row = m_water.data() + std::size_t( z ) * samples_x();
                for( u32 x = rect.x0; x < rect.x1; ++x )
                {
                    fn( x, z, row[ x ] );
                }
            }
            mark( rect );
        }

        void set( u32 x, u32 z, float height );
        // 全部を入れ替える(new_heights.size() == samples_x() × samples_z())。両方を変えるなら 2 つを取る形が速い(描く水面を 1 回で作る)
        void assign( std::span<const float> new_heights );
        void assign_water( std::span<const float> new_water );
        void assign( std::span<const float> new_heights, std::span<const float> new_water );

        sample_rect clip( sample_rect rect ) const noexcept;
        sample_rect bounds() const noexcept { return { 0, 0, samples_x(), samples_z() }; }

        // 変わったもの(前に呼んでから)。呼ぶと記録を消す
        height_field_changes take_changes();
        // まだ take_changes() していない変更(記録を消さずに見る)
        bool pending_reset() const noexcept { return m_reset; }
        std::span<const u32> pending_tiles() const noexcept { return m_dirty_list; }
        u64 revision() const noexcept { return m_revision; }   // 書き換えるたびに変わる(ほかの height_field と重ならない値)

    private:
        void mark( sample_rect rect );   // 描く水面を作り直し、変わったタイルを記録する
        sample_rect shape( sample_rect rect );   // 描く水面を作り直し、値が変わったサンプルを囲む長方形を返す
        sample_rect grow( sample_rect rect, u32 by ) const noexcept;
        float bilinear( std::span<const float> values, glm::vec2 world_xz ) const noexcept;

        height_field_desc m_desc;
        std::vector<float> m_heights;
        std::vector<float> m_water;
        std::vector<float> m_surface;
        std::vector<u8> m_dirty;      // タイルごと
        std::vector<u32> m_dirty_list;
        bool m_reset = false;
        u64 m_revision = 0;
    };
}
