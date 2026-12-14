#pragma once

// NavMesh のファイル(.nnav)の形式。asset::chunk_file のストレージ(ヘッダー・目次・チャンク)に、次のチャンクを置く:
//
//   INFO  nav_info × 1              エージェント・作り方・原点・タイルの上限
//   NAME  char                       エージェントの名前(UTF-8、終端なし)
//   LINK  link_record × link の数    off-mesh link(無ければ空)
//   TILE  tile_record × 数           焼いたタイル(layer は 0)か、動く障害物を使う NavMesh の中間データのレイヤー
//   DATA  byte                       タイルのデータをつなげたもの(tile_record の offset・size)
//
// ヘッダーの asset_guid は NavMesh の GUID(焼いたばかりのものは無し)。リトルエンディアン。

#include "ne/asset/chunk_file.h"
#include "ne/core/types.h"

namespace ne::nav::nav_format
{
    using asset::chunk_file::make_fourcc;

    inline constexpr u32 magic = make_fourcc( 'N', 'E', 'N', 'V' );
    inline constexpr u32 version = 1;   // 形式のバージョン(変えたら上げる。違うバージョンは読まない。焼き直す)

    inline constexpr u32 chunk_info = make_fourcc( 'I', 'N', 'F', 'O' );
    inline constexpr u32 chunk_name = make_fourcc( 'N', 'A', 'M', 'E' );
    inline constexpr u32 chunk_links = make_fourcc( 'L', 'I', 'N', 'K' );
    inline constexpr u32 chunk_tiles = make_fourcc( 'T', 'I', 'L', 'E' );
    inline constexpr u32 chunk_data = make_fourcc( 'D', 'A', 'T', 'A' );

    struct nav_info
    {
        // エージェントの半径(m)。この下の max_slope までは agent_type の値
        float radius;
        float height;
        float max_climb;
        float max_slope;
        // ボクセルの XZ の大きさ(m)。この下の max_obstacles までは build_settings の値
        float cell_size;
        float cell_height;
        u32 tile_size;
        float max_edge_length;
        float max_simplification;
        u32 min_region_cells;
        u32 merge_region_cells;
        float detail_sample_distance;
        float detail_max_error;
        u32 dynamic_obstacles;   // 動く障害物を使う(0 / 1)
        u32 max_obstacles;
        // タイル (0, 0) の XZ の角。この下の max_tiles までは nav_mesh_desc の値
        float origin[ 3 ];
        u32 max_tiles;
    };
    static_assert( sizeof( nav_info ) == 76 );

    struct link_record
    {
        float start[ 3 ];
        float end[ 3 ];
        float radius;
        u32 bidirectional;   // 両方向に渡れる(0 / 1)
        u32 area;            // リンクのエリア(area_id)
        u32 kind;            // リンクの種類(link_kind)
    };
    static_assert( sizeof( link_record ) == 40 );

    struct tile_record
    {
        i32 x;
        i32 z;
        u32 layer;
        u32 size;      // タイルのデータのバイト数
        u64 offset;    // DATA チャンクの中の、タイルのデータの位置(バイト)
    };
    static_assert( sizeof( tile_record ) == 24 );
}
