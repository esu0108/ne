// 浅水方程式の水(terrain::shallow_water の CPU 版と、terrain::gpu_shallow_water・shallow_water.hlsl の GPU 版)が共有する定義と式。
//
// 格子: 地形のサンプルごとに水深、サンプルの間の面ごとに単位幅の流量(m²/s)。セル (x, z) の東の面(x と x + 1 の間)と南の面(z と z + 1 の間)を
//   そのセルが持つ。タイル(shallow_water_tile × shallow_water_tile)の西・北の隣のタイルを持たない(全部が海)ときは、タイルが西・北の縁の面も持つ。
// 解き方: 慣性形式(LISFLOOD-FP。Bates ほか 2010)に、前後の面の流量と混ぜる θ(de Almeida ほか 2012)と、フルード数の上限を足したもの。
// GPU の 1 ステップ(起きているタイルごとに 1 グループ。スレッドはタイルのサンプル):
//   copy  : east・south をステップの始めの値として east_old・south_old へコピーする
//   faces : 面の流量(face_flux)。タイルの面の水深の一番大きな値を状態(shallow_water_tile_status::face_depth)へ
//   limit : 出ていく水がセルの水より多ければ、出ていく流量に掛ける割合(セルごと)
//   apply : 面ごとに、水の出ていく側のセルの割合を掛ける(面を書くのは面を持つタイルだけ)
//   depth : 水深(面の出入り、湧く水、地図の縁の外との出入り)と、タイルの状態
// reset は新しく持ったタイルの枠を水の無い状態にする(fresh の枠の並びごとに 1 グループ)。
// falls は持っているタイルごと: 流れのある面で、両側の水面の差が大きい所を滝の面として並べる(u11 = shallow_water_fall の並び、u12 = 数)。
//   CPU が読み戻し、隣どうしをまとめて滝(terrain::waterfall)にする
// 描く側のための段(水が変わったタイルとその隣だけ。list はタイルの番号):
//   wet   : サンプルの水面(水の中だけ。水の外は shallow_water_no_level)と、水際までの距離を u9 へ(shallow_water_wet)。
//           水の中 = 水深が wet_depth 以上か、水面を保つサンプル(海)か、流れている薄い水(単位幅の流量が thin_flow 以上。地面の film_depth 上に描く。
//           細い沢の急な所は水深が数 mm)。水際 = 乾いた隣(周り 8 サンプル)へ向かう線の上で、水面が地面(サンプルの間は線形)と交わる所
//   shore : 水際までの距離(m)と近くの水面を u10 へ(shallow_water_shore)。水の中のサンプルは −(水際までの距離)と自分の水面。
//           水の外は、周り shore_radius サンプルの四角の中の水の中のサンプルについての「まっすぐな距離 − そのサンプルから水際まで」の一番小さい値
//           (水際は水の中のサンプルの並びより滑らかなので、水辺の帯の縁が格子の階段にならない)。無ければ shallow_water_no_shore。
//           水面は一番近い水の中のサンプルのもの。隣(周り 8 サンプル)はどれも同じ近さとし、その中の一番高い水面を取る
// 水は水深だけを持つ。描く側(terrain_common.hlsli の水面・岸)は shore の結果から描く水面を作る
#ifndef NE_INTEROP_SHALLOW_WATER_H
#define NE_INTEROP_SHALLOW_WATER_H

#include "ne/interop/types.h"

#ifdef __HLSL_VERSION
#define NE_SHALLOW_WATER_FN
#else
#define NE_SHALLOW_WATER_FN inline
#include <algorithm>
#include <cmath>
#endif

namespace ne
{
    namespace shader
    {
        static const uint shallow_water_tile = 32;                                         // タイルの一辺(サンプル。terrain::water_tiles::tile)
        static const uint shallow_water_tile_cells = shallow_water_tile * shallow_water_tile;
        static const uint shallow_water_no_slot = 0xFFFFFFFFu;                             // タイルの表: 持っていない
        static const uint shallow_water_asleep = 0x80000000u;                              // タイルの表: 眠っている(下位は枠の番号)
        static const uint shallow_water_max_groups_x = 65535u;                             // 1 回のディスパッチの x のグループの上限

        // タイルの、前のステップの結果(枠ごと。depth が書き、CPU が読み戻す)
        struct shallow_water_tile_status
        {
            uint  wet;          // 水のあるサンプルがある(0 か 1)
            float change;       // 水深の変わる速さの一番大きな値(m/s。wet_depth より浅い所は数えない)
            float face_depth;   // 面の水深の一番大きな値(m。faces が書く)
            float max_depth;    // 水深の一番大きな値(m)
            float drain;        // 地図の縁から外へ流れ出た水の速さ(m³/s)
            float shore_moved;  // shore の値が前に作ったときから動いた量の一番大きな値(shore が書く。1 で「見た目に出るだけ動いた」)
            uint  padding0;
            uint  padding1;
        };
        NE_SHADER_SIZE( shallow_water_tile_status, 32 );

        // 湧く所(タイルの番号の順に並べ、shallow_water_constants::source_ranges でタイルごとの区間を引く)
        struct shallow_water_source
        {
            uint  cell;   // タイルの中のサンプル(z × shallow_water_tile + x)
            float flow;   // m³/s
        };
        NE_SHADER_SIZE( shallow_water_source, 8 );

        // 描く側のための段の値
        static const float shallow_water_no_level = -3.0e38f;   // wet: 水の外(terrain::no_water)
        static const float shallow_water_no_shore = 3.0e38f;    // shore: 近くに水が無い
        // shore_moved の 1 にあたる動き: 水面(m)と、水際までの距離(m)。水が現れた・消えた所は shallow_water_shore_replaced。
        // CPU がタイルごとに足し、1 に届いたら「動いた」と知らせる(gpu_shallow_water::shore_moved_since()。
        // 地面の見た目をためたページ(ne.terrain)が作り直す)
        static const float shallow_water_moved_level = 0.002f;
        static const float shallow_water_moved_distance = 0.1f;
        static const float shallow_water_shore_replaced = 1000.0f;

        // wet の結果(サンプルごと)
        struct shallow_water_wet
        {
            float level;   // 水面(m。水の外は shallow_water_no_level)
            float inset;   // 水際までの距離(m。水の中だけ。乾いた隣が無ければサンプルの間隔)
        };
        NE_SHADER_SIZE( shallow_water_wet, 8 );

        // shore の結果(サンプルごと)
        struct shallow_water_shore
        {
            float distance;   // 水際まで(m。水の中は負か 0、水の外は正。近くに水が無ければ shallow_water_no_shore)
            float level;      // 近くの水面(m。近くに無ければ shallow_water_no_level)
        };
        NE_SHADER_SIZE( shallow_water_shore, 8 );

        // ステップの定数(b1)。UAV は u0 = depth、u1 = east、u2 = south、u3 = east_old、u4 = south_old、u5 = limit(枠ごとに tile_cells 個の float)、
        // u6 = west、u7 = north(枠ごとに shallow_water_tile 個)、u8 = shallow_water_tile_status(枠ごと)、
        // u9 = wet(枠ごとに tile_cells 個の shallow_water_wet)、u10 = shore(枠ごとに tile_cells 個の shallow_water_shore)
        struct shallow_water_constants
        {
            uint  tiles;          // タイルの表(タイルの番号ごとに uint: 枠の番号 | shallow_water_asleep。持っていなければ shallow_water_no_slot)
            uint  list;           // 動かすタイルの番号の並び(reset は枠の番号の並び)
            uint  count;          // list の数
            uint  heights;        // 地形の高さ(サンプルごとに float2 = 地面、水面。x が先。.x だけ読む)
            uint  fixed;          // 水面を保つサンプル(1 ビットずつ、u32 に 32 個、x が先。無ければ invalid_index)
            uint  sources;        // shallow_water_source の並び(無ければ invalid_index)
            uint  source_ranges;  // タイルの番号ごとの uint2(sources の始め、数)
            uint  samples_x;
            uint  samples_z;
            uint  tiles_x;
            uint  open_edges;     // 0 でなければ地図の縁から外へ流れ出る
            float spacing;        // サンプルの間隔(m)
            float dt;             // ステップの時間(秒)
            float gravity;
            float manning;        // マニングの粗度係数
            float theta;          // 前後の面と混ぜる割合(1 なら混ぜない)
            float max_froude;     // 面の流量の上限 max_froude × h × √(g h)(0 以下なら無し)
            float wet_depth;      // これより浅い水深の揺れは change に数えない(m)
            float fixed_level;    // 水面を保つ高さ(m)
            float fall_min_drop;     // falls: 面の両側の水面の差がこれより大きく、
            float fall_min_flow;     //        高い側から流れ出る流量(m²/s)がこれより大きい面を滝の面にする
            uint  fall_capacity;     // falls: 並べる滝の面の上限
            float source_scale;      // 湧く量に掛ける(大雨・干ばつ)
            uint  edges;             // 地図の縁の外の水(shallow_water_edge の並び。edge_index_z・edge_index_x の順。無ければ invalid_index)
            float edge_distance;     // 縁のサンプルから、edges の水面の所までの距離(m)
            float thin_flow;         // wet: 流れている薄い水の単位幅の流量(m²/s。0 なら薄い水は水の外)
            float film_depth;        // wet: 薄い水を描く、地面からの高さ(m)
            uint  shore_radius;      // shore: 探す範囲(サンプル)
        };
        NE_SHADER_SIZE( shallow_water_constants, 112 );

        // 地図の縁の外の水(縁のサンプルごと): 北の縁(z = 0)の samples_x 個、南の縁(z = samples_z − 1)の samples_x 個、
        // 西の縁(x = 0)の samples_z 個、東の縁(x = samples_x − 1)の samples_z 個の順
        static const float shallow_water_no_edge_level = -3.0e38f;   // これ以下の level は外に水が無い(terrain::no_water)
        struct shallow_water_edge
        {
            float level;      // 外の水面(m)
            uint  standing;   // 0 でなければ湖・海(外の水面より低くなれば外から水が入る。川は外から入らない。入る水は湧く所で入れる)
        };
        NE_SHADER_SIZE( shallow_water_edge, 8 );

        // 滝の面(falls が並べ、CPU が読み戻して隣どうしをまとめる)
        static const uint shallow_water_fall_east = 0;    // 滝の上端のサンプルから +x へ落ちる
        static const uint shallow_water_fall_west = 1;    // −x へ
        static const uint shallow_water_fall_south = 2;   // +z へ
        static const uint shallow_water_fall_north = 3;   // −z へ
        struct shallow_water_fall
        {
            uint  sample;      // 滝の上端のサンプル(x | z << 16)
            uint  direction;   // shallow_water_fall_*
            float top;         // 滝の上端の水面(m)
            float drop;        // 落ちた先の水面との差(m)
            float flow;        // 滝の上端の面の単位幅の流量(m²/s。正)
            uint  padding0;
            uint  padding1;
            uint  padding2;
        };
        NE_SHADER_SIZE( shallow_water_fall, 32 );

        // ---- 共有の式 ----
        namespace shallow_water
        {
#ifndef __HLSL_VERSION
            using std::abs;
            using std::max;
            using std::min;
            using std::pow;
            using std::sqrt;
#endif

            struct face_result
            {
                float flux;    // 面の流量(m²/s。0 から 1 の向きが正)
                float depth;   // 面の水深(m。流れない面は 0)
            };

            // 面の流量(慣性形式)。b0・b1 は 2 つのセルの地面、e0・e1 は水面。面の水深 = 2 つの水面の高いほう − 2 つの地面の高いほう。
            // q はステップの始めの値、around はその前後(同じ向き)の面の値の平均。n2 はマニングの係数の 2 乗、l はサンプルの間隔
            NE_SHALLOW_WATER_FN face_result face_flux( float q, float around, float b0, float b1, float e0, float e1, float dt, float l, float gravity, float n2,
                                                        float theta, float max_froude )
            {
                face_result face;
                face.flux = 0.0f;
                face.depth = 0.0f;
                const float h = max( e0, e1 ) - max( b0, b1 );
                if( h <= 1e-4f )
                {
                    return face;
                }
                face.depth = h;
                const float mixed = theta * q + ( 1.0f - theta ) * around;
                const float next = ( mixed - gravity * h * dt * ( e1 - e0 ) / l ) / ( 1.0f + gravity * dt * n2 * abs( q ) / pow( h, 7.0f / 3.0f ) );
                if( max_froude <= 0.0f )
                {
                    face.flux = next;
                    return face;
                }
                const float cap = max_froude * h * sqrt( gravity * h );
                face.flux = min( max( next, -cap ), cap );
                return face;
            }

            // 縁のサンプル (x, z) の、縁の外の水の並びの番号。北・南の縁の番号と西・東の縁の番号(その縁に無ければ invalid_index。角は両方)
            NE_SHALLOW_WATER_FN uint edge_index_z( uint x, uint z, uint samples_x, uint samples_z )
            {
                return z == 0u ? x : ( z + 1u == samples_z ? samples_x + x : invalid_index );
            }
            NE_SHALLOW_WATER_FN uint edge_index_x( uint x, uint z, uint samples_x, uint samples_z )
            {
                return x == 0u ? 2u * samples_x + z : ( x + 1u == samples_x ? 2u * samples_x + samples_z + z : invalid_index );
            }

            // 地図の縁のセルから外へ 1 ステップに流れ出る水深(m。負なら外から入る。等流)。ground は縁のセルの地面、depth は水深。
            // - 外の水(outside。縁から distance の所の水面)があれば、水面との差の傾きで、水面がそろう所まで流れ出る。
            //   湖・海(standing)なら、水面が外より低くなれば外から入る(外の水面は変わらない大きな水。波で水が出ていくだけにならない)
            // - 無ければ(shallow_water_no_edge_level 以下)、slope(内側の隣からの地面の傾き。平らでも少しは出る)で流れ出る
            NE_SHALLOW_WATER_FN float edge_outflow( float depth, float ground, float outside, bool standing, float distance, float slope, float manning, float dt,
                                                    float l )
            {
                const float n = max( manning, 1e-3f );
                if( outside <= shallow_water_no_edge_level )
                {
                    const float q = pow( depth, 5.0f / 3.0f ) * sqrt( max( slope, 1e-3f ) ) / n;
                    return min( depth, q * dt / l );
                }
                const float drop = ground + depth - outside;
                const float run = max( distance, l );
                if( drop > 0.0f )
                {
                    const float q = pow( depth, 5.0f / 3.0f ) * sqrt( drop / run ) / n;
                    return min( min( depth, drop ), q * dt / l );
                }
                const float h = outside - ground;   // 外から入るときの面の水深
                if( !standing || drop == 0.0f || h <= 0.0f )
                {
                    return 0.0f;
                }
                const float q = pow( h, 5.0f / 3.0f ) * sqrt( -drop / run ) / n;
                return -min( -drop, q * dt / l );
            }
        }
    }
}

#undef NE_SHALLOW_WATER_FN

#endif
