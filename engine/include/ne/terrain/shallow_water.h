#pragma once

// 浅水方程式で地形の上の水を流す(CPU 版。GPU 版と同じ計算で、テストと見比べに使う)。
//
// - 解き方: LISFLOOD-FP の慣性形式(Bates ら 2010)に、面の流量を前後の面と混ぜる θ(de Almeida ら 2012)。浅水方程式から移流の項を省き、セルの間の面を通る単位幅の流量 q(m²/s)を
//   q ← ( q − g h dt ∂η/∂x ) / ( 1 + g dt n² |q| / h^(7/3) ) で陽に進める(n は Manning の粗さ、h は面の水深 =
//   2 つの水面の高いほう − 2 つの地面の高いほう、η は水面)。水深は面の流量の出入りで変える。
//   セルから出ていく水がセルの水より多いときは、出ていく流量を縮める(水深が負にならない)。流れの速さはフルード数 max_froude までに抑える。
// - 格子は height_field のサンプル(セル = サンプル。間隔 spacing)。地面は毎ステップ field から読む(地形を変えれば、その上の水が動く)。
// - 1 ステップの時間は dt = courant × spacing / √(g × 一番深い水深)(max_step まで)。
// - 水のある所だけを持つ: tile × tile サンプルのタイルごとに、水のあるタイルとその周り 1 つのタイルだけを持って計算する
//   (水は 1 ステップでタイルの一辺より遠くへは動かない)。水が無くなったタイルは手放す。
// - 眠るタイル: 水深の変わる速さ(wet_depth より浅い薄い膜は数えない)が sleep_rate より小さいまま sleep_after 秒たったタイルは眠る(計算せず、水深と面の流量はそのまま。
//   1 ステップの時間にも数えない。落ち着いた湖・川)。隣の起きているタイルの水深が wake_rate より速く変わるか、wake() で起きる
//   (地形を変えたときは、変えた所を wake() する)。
// - 湧く所(sources): サンプルごとの流量(m³/s)。川の始まりなど。
// - 水面を保つ所(fixed): 海。そこの水面はいつも fixed_level(地面がそれより高ければ水は無い)。計算はしない(全部が海のタイルは持たない。
//   隣のタイルが海との間の面を受け持つ)。1 ステップの時間を決める水深にも数えない(深い海で時間が細かくならない)
// - 地形の縁: open_edges なら縁のサンプルから外へ、等流(Manning)の流量で流れ出る(川が地図の外へ出る)。そうでなければ壁。
//   縁の外の水(set_edges。地図の外に続く湖・海・川の水面)があれば、その水面との差の傾きで、水面がそろう所まで流れ出る。湖・海なら外から入りもする
//   (波で水が出ていくだけにならない)。川は外から入らない(外から入る川は湧く所 sources で入れる)。外の水が無ければ、内側の隣からの地面の傾きで流れ出る
//
//     terrain::shallow_water water( field );
//     water.set_sources( sources );
//     water.fill_from( field );                  // 書いた水面から始める
//     water.advance( field, delta_time, &jobs ); // ゲームの時間を進める
//     water.write_water( field );                // 水面を field に書く(建物・道の判定と描画)

#include "ne/core/math.h"
#include "ne/core/types.h"
#include "ne/terrain/height_field.h"
#include "ne/terrain/water_tiles.h"

#include <span>
#include <vector>

namespace ne::job
{
    class scheduler;
}

namespace ne::terrain
{
    struct shallow_water_settings
    {
        float manning = 0.035f;     // Manning の粗さ(s/m^(1/3)。自然の川で 0.03〜0.05)
        float courant = 0.7f;       // 1 ステップの時間の割合(1 より小さく)
        float theta = 0.8f;         // 面の流量を前後の面の流量と混ぜない割合(de Almeida ら 2012。1 なら混ぜない。流れの速い所の揺れを抑える)
        float max_froude = 1.0f;    // 面の流れの速さを、フルード数がこれまでに抑える(|q| ≤ max_froude × h √(g h)。0 なら抑えない)。
                                    // 慣性形式は流れが波より速い所(急な沢)で 1 ステップごとに揺れ続ける。抑えると急な所の水は実際より遅く厚い
        float max_step = 0.5f;      // 1 ステップの時間の上限(秒)
        float gravity = 9.81f;
        float wet_depth = 0.01f;    // これより浅い水は field に書かない(水の外。斜面に残る薄い膜)
        bool open_edges = true;     // 地形の縁から水が外へ流れ出る
        water_sleep_settings sleep; // 眠る・起きる
    };

    // 地図の縁の外の水(縁のサンプルごと。shallow_water::set_edges)
    struct water_edge
    {
        float level = no_water;   // 外の水面(no_water なら外に水が無い)
        bool standing = false;    // 湖・海(水面が外より低くなれば外から入る)。川なら false
    };

    // 湧く所: サンプル (x, z) から flow(m³/s)
    struct water_source
    {
        u32 x = 0;
        u32 z = 0;
        float flow = 0.0f;
    };

    class shallow_water
    {
    public:
        static constexpr u32 tile = water_tiles::tile;   // タイルの一辺(サンプル)

        shallow_water() = default;
        explicit shallow_water( const height_field& field, const shallow_water_settings& water_settings = {} );

        const shallow_water_settings& settings() const noexcept { return m_settings; }
        u32 samples_x() const noexcept { return m_tiles.samples_x(); }
        u32 samples_z() const noexcept { return m_tiles.samples_z(); }
        const water_tiles& tiles_map() const noexcept { return m_tiles; }

        void set_sources( std::span<const water_source> sources );
        // 湧く量に掛ける倍率(大雨・干ばつ。1 が平常)。変われば全部起こす
        void set_source_scale( float scale );
        float source_scale() const noexcept { return m_source_scale; }
        // 水面を保つサンプル(0 でないもの。samples_x × samples_z 個。空なら無し)と水面の高さ
        void set_fixed( std::vector<u8> mask, float level );
        // 地図の縁の外の水と、縁のサンプルからその水面の所までの距離(m)。2 × (samples_x + samples_z) 個で、北の縁(z = 0)の samples_x 個、
        // 南の縁の samples_x 個、西の縁(x = 0)の samples_z 個、東の縁の samples_z 個の順(角は両方の縁の水面の低いほう)。空なら無し
        void set_edges( std::span<const water_edge> edges, float distance );
        // field の書いた水面から水深を作る(水の中のサンプルの水面 − 地面。前の水と流れは捨てる)
        void fill_from( const height_field& field );

        // rect(サンプル)にかかるタイルとその周り 1 つを起こす(地形を変えたとき)
        void wake( sample_rect rect ) { m_tiles.wake( rect ); }

        // 1 ステップ進める(dt は courant から決め、max_dt を超えない)。進めた時間を返す
        float step( const height_field& field, float max_dt, job::scheduler* jobs = nullptr );
        // seconds だけ進める(何ステップか。最後のステップは残りの時間)。ステップの数を返す
        u32 advance( const height_field& field, float seconds, job::scheduler* jobs = nullptr );

        // サンプルの水深(メートル。海のサンプルは 0。水面は fixed_level)と、サンプルの真ん中の単位幅の流量(m²/s。x, z。両側の面の平均)
        float depth( u32 x, u32 z ) const noexcept;
        glm::vec2 flow( u32 x, u32 z ) const noexcept;
        double volume() const noexcept;       // 水の体積(m³。海を除く)
        double outflow() const noexcept { return m_outflow; }   // 縁から流れ出た水の合計(m³。眠っているタイルは眠る前の速さで数える)
        u32 tiles() const noexcept { return static_cast<u32>( m_tiles.live().size() ); }   // 持っているタイルの数
        u32 awake_tiles() const noexcept { return m_tiles.awake_count(); }                 // そのうち起きているタイルの数

        // 水面を field に書く(水深が wet_depth 以上のサンプルは地面 + 水深、ほかは no_water)。変わったタイルだけを書き換える
        void write_water( height_field& field ) const;

    private:
        // 枠ごとの水(tile × tile)
        struct tile_state
        {
            std::vector<float> depth;
            std::vector<float> east;        // セルの東(x + 1)の面の流量(+ は東へ)
            std::vector<float> south;       // セルの南(z + 1)の面の流量(+ は南へ)
            std::vector<float> east_old;    // ステップの始めの east・south(前後の面の流量と混ぜるのに読む)
            std::vector<float> south_old;
            std::vector<float> limit;       // そのステップで出ていく流量に掛ける割合(1 以下。水深が負にならない)
            std::vector<float> west;        // 西隣のタイルを持っていない(全部が海)ときの、西の縁の面の流量(tile 個。+ は東へ)
            std::vector<float> north;       // 北隣のタイルを持っていないときの、北の縁の面の流量(+ は南へ)
        };

        tile_state* tile_at( u32 x, u32 z ) noexcept;
        const tile_state* tile_at( u32 x, u32 z ) const noexcept;
        bool asleep_at( u32 x, u32 z ) const noexcept;
        static u32 local( u32 x, u32 z ) noexcept { return ( z % tile ) * tile + ( x % tile ); }
        bool is_fixed( u32 x, u32 z ) const noexcept { return !m_fixed.empty() && m_fixed[ std::size_t( z ) * samples_x() + x ] != 0; }
        float fixed_depth( const height_field& field, u32 x, u32 z ) const noexcept;
        water_edge edge_at( u32 x, u32 z ) const noexcept;   // 縁のサンプルの外の水
        tile_state& state_of( u32 slot );   // 枠の水(無ければ作る)
        void reset( u32 t );                // 新しく持ったタイルを水の無い状態に

        shallow_water_settings m_settings;
        water_tiles m_tiles;
        float m_spacing = 1.0f;
        std::vector<tile_state> m_states;    // 枠ごと
        std::vector<float> m_source;         // サンプルごとの湧く流量(m³/s。空なら無し)
        float m_source_scale = 1.0f;
        std::vector<u8> m_fixed;
        float m_fixed_level = 0.0f;
        std::vector<water_edge> m_edges;
        float m_edge_distance = 0.0f;
        double m_outflow = 0.0;
    };
}
