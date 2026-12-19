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
// falls は持っているタイルごと: 流れのある面で、両側の水面の差が大きい所を滝の面として並べる(u9 = shallow_water_fall の並び、u10 = 数)。
//   CPU が読み戻し、隣どうしをまとめて滝(terrain::waterfall)にする
// 水は水深だけを持つ。描く側(terrain_common.hlsli の水面・岸)はタイルの表・水深・水面を保つサンプルから水面を作る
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
            uint  padding0;
            uint  padding1;
            uint  padding2;
        };
        NE_SHADER_SIZE( shallow_water_tile_status, 32 );

        // 湧く所(タイルの番号の順に並べ、shallow_water_constants::source_ranges でタイルごとの区間を引く)
        struct shallow_water_source
        {
            uint  cell;   // タイルの中のサンプル(z × shallow_water_tile + x)
            float flow;   // m³/s
        };
        NE_SHADER_SIZE( shallow_water_source, 8 );

        // ステップの定数(b1)。UAV は u0 = depth、u1 = east、u2 = south、u3 = east_old、u4 = south_old、u5 = limit(枠ごとに tile_cells 個の float)、
        // u6 = west、u7 = north(枠ごとに shallow_water_tile 個)、u8 = shallow_water_tile_status(枠ごと)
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
            uint  padding0;
            uint  padding1;
            uint  padding2;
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
