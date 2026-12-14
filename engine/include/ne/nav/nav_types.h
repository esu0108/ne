#pragma once

// NavMesh の共通の型(ne::nav)。
//
// - 座標はワールド(メートル、+Y が上)。タイルは XZ の平面を正方形に分けたもの(高さの方向には分けない)
// - エリア: 三角形・多角形ごとの通り方の種類(0〜62)。0 は「通れない」。既定は ground(1)。
//   名前は付けず番号で持つ(ゲームが意味を決める。query_filter でコストを付ける)
// - エージェントの種類ごとに別の NavMesh を作る(半径・高さ・段差・坂が違うと、通れる所が違う)

#include "ne/core/types.h"

#include <glm/glm.hpp>

#include <string>

namespace ne::nav
{
    using area_id = u8;
    inline constexpr area_id not_walkable = 0;
    inline constexpr area_id ground = 1;
    inline constexpr u32 area_count = 63;   // エリアの番号の数(0〜62)

    // 歩くエージェントの大きさと動ける範囲
    struct agent_type
    {
        std::string name = "default";
        float radius = 0.4f;      // エージェントの半径(メートル。壁からこれだけ離れて歩く)
        float height = 1.8f;      // エージェントの高さ(メートル。頭の上に要る空き)
        float max_climb = 0.4f;   // 上り下りできる段差の高さ(メートル)
        float max_slope = 45.0f;  // 歩ける坂の角度(度)
        friend bool operator==( const agent_type&, const agent_type& ) = default;
    };

    // 作り方(細かさと速さの釣り合い)
    struct build_settings
    {
        float cell_size = 0.2f;              // XZ のボクセルの大きさ(メートル。半径の半分くらい)
        float cell_height = 0.1f;            // Y のボクセルの大きさ(メートル)
        u32 tile_size = 64;                  // タイルの 1 辺のセルの数(1 辺 = cell_size × tile_size メートル)
        float max_edge_length = 12.0f;       // 多角形の辺の長さの上限(メートル。0 で無し)
        float max_simplification = 1.3f;     // 輪郭を簡単にするときに外れてよい距離(セル)
        u32 min_region_cells = 64;           // これより小さい孤立した島は捨てる(セルの数)
        u32 merge_region_cells = 400;        // これより小さい領域は隣と合わせる(セルの数)
        float detail_sample_distance = 6.0f; // 高さの詳細の見本の間隔(セル。0 で詳細を作らない)
        float detail_max_error = 1.0f;       // 高さの詳細が外れてよい距離(cell_height の倍)
        // 動く障害物(nav_obstacle)で穴を開けられるようにする。タイルの中間データ(DetourTileCache の layer)も .nnav に持ち、
        // 読み込むときにそこからタイルを作る(高さの詳細は無い。.nnav は大きくなる)。tile_size + 外側の分は 255 セルまで
        bool dynamic_obstacles = false;
        u32 max_obstacles = 256;             // 同時に穴を開けられる障害物の数の上限
        friend bool operator==( const build_settings&, const build_settings& ) = default;
    };

    // off-mesh link(NavMesh の離れた所をつなぐ。跳ぶ・飛び降りる・梯子)の渡り方。ゲームがアニメーションを選ぶ
    enum class link_kind : u8
    {
        walk,    // まっすぐ歩いて渡る
        jump,    // 放物線で跳んで渡る
        climb,   // まっすぐ渡る(はしご。歩く速さの半分)
    };

    struct off_mesh_link
    {
        glm::vec3 start = glm::vec3( 0.0f );   // 始点(ワールド)
        glm::vec3 end = glm::vec3( 0.0f );
        float radius = 0.5f;                   // リンクの端を、この半径の中の NavMesh につなぐ(m)
        bool bidirectional = true;             // 逆向きにも渡れる
        area_id area = ground;                 // リンクのエリア(コストと除外は query_filter が決める)
        link_kind kind = link_kind::jump;
        friend bool operator==( const off_mesh_link&, const off_mesh_link& ) = default;
    };

    // link を渡る途中の位置(t: 0 〜 1)。跳ぶときは放物線(高さは水平の距離の 1/4、0.3 m 以上 + 上る分)。crowd が動かし、デバッグ描画が描く
    inline glm::vec3 link_point( const glm::vec3& from, const glm::vec3& to, link_kind kind, float t ) noexcept
    {
        glm::vec3 p = from + ( to - from ) * t;
        if( kind == link_kind::jump )
        {
            const float horizontal = glm::length( glm::vec2( to.x - from.x, to.z - from.z ) );
            const float rise = to.y > from.y ? to.y - from.y : 0.0f;
            const float height = ( horizontal * 0.25f > 0.3f ? horizontal * 0.25f : 0.3f ) + rise;
            p.y += 4.0f * height * t * ( 1.0f - t );
        }
        return p;
    }

    struct tile_coord
    {
        i32 x = 0;
        i32 z = 0;
        friend bool operator==( const tile_coord&, const tile_coord& ) = default;
        friend auto operator<=>( const tile_coord&, const tile_coord& ) = default;
    };
}
