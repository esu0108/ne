#pragma once

// 地形の LOD(CDLOD: Strugar 2010)。四分木のノードごとに高さの最小・最大を持ち、視点からの距離で LOD を選ぶ。
//
// - ノード: LOD 0 はタイル(tile_cells × tile_cells のセル)。LOD が 1 つ上がるごとに一辺が 2 倍。どの LOD のノードも同じ
//   patch_quads × patch_quads の格子で描くので、LOD L の頂点の間隔は spacing × 2^L
// - LOD L を使うのは視点から range( L ) まで(range( L ) = detail_distance × 2^L)。範囲の終わりの morph_ratio の幅で、
//   奇数番目の頂点を偶数番目へ寄せて LOD L + 1 の形に近づける(シェーダーが頂点ごとに距離で決める。継ぎ目に隙間ができない)
// - 選び方: 親が細かい LOD の範囲にかかれば 4 つの子に分ける。範囲にかからない子は、子の大きさのまま LOD を 1 つ粗くした形で描く
//   (頂点が全部寄るので親の LOD の形になる)
// - 影のパスは、視点(LOD を選ぶ位置)はメインのカメラのまま、視錐台だけをカスケードにして選ぶ(影と地形の形がずれない)

#include "ne/core/math.h"
#include "ne/core/types.h"
#include "ne/terrain/height_field.h"

#include <array>
#include <span>
#include <vector>

namespace ne::terrain
{
    inline constexpr u32 patch_quads = tile_cells;   // 1 つのノードを描く格子の一辺(四角の数)
    inline constexpr u32 max_lod_levels = 16;

    struct lod_settings
    {
        float detail_distance = 256.0f;   // 一番細かい LOD(LOD 0)を使う距離(メートル)。LOD が 1 つ粗くなるごとに 2 倍。隣の LOD との差を 1 にするため、LOD 1 のノードの対角線より長くする
        float morph_ratio = 0.35f;        // LOD の範囲の終わりのこの割合の幅で、次の LOD の形に寄せる(0〜0.9)
    };

    // LOD level の範囲(視点からの距離。メートル)。morph_start から morph_end の間で次の LOD の形に寄せる
    struct lod_range
    {
        float morph_start = 0.0f;
        float morph_end = 0.0f;
    };
    lod_range lod_range_of( const lod_settings& settings, u32 level ) noexcept;

    // 描くノード
    struct lod_node
    {
        glm::vec2 origin = { 0.0f, 0.0f };   // ワールドの x, z(ノードの角)
        float size = 0.0f;                   // 一辺(メートル。patch_quads × 頂点の間隔)
        u32 level = 0;
    };

    // lod_tree の外から足す、水のあるノードのフラグ(水の計算が持つタイル。LOD ごとに nodes_x × nodes_z、x が先)
    struct water_node_mask
    {
        std::vector<std::vector<u8>> levels;
        std::vector<u32> nodes_x;
        bool has( u32 level, u32 x, u32 z ) const noexcept
        {
            return level < levels.size() && levels[ level ][ std::size_t( z ) * nodes_x[ level ] + x ] != 0;
        }
    };

    struct lod_query
    {
        glm::vec3 lod_position = { 0.0f, 0.0f, 0.0f };   // LOD を選ぶ位置(メインのカメラ)
        math::frustum frustum;                           // 見える範囲(外のノードは描かない)
        lod_settings settings;
        bool water = false;                              // 水のあるノードだけを選ぶ(水面を描く)
        const water_node_mask* extra_water = nullptr;    // water のとき、これにフラグのあるノードも選ぶ(大きさは木と同じ)
        // 穴(遠景の層で、内側の層が描く長方形。ワールドの x, z)。穴の縁より内側に収まるノードは選ばない
        // (縁に触れるノードは選ぶ: 縁の内側の三角形がスカートになる。terrain_frame::hole)。hole_min >= hole_max なら穴は無い
        glm::vec2 hole_min = { 0.0f, 0.0f };
        glm::vec2 hole_max = { 0.0f, 0.0f };
    };

    class lod_tree
    {
    public:
        // 高さの最小・最大を作り直す
        void rebuild( const height_field& field );
        // 変わったタイルの最小・最大と、その先祖を作り直す(大きさが同じであること)
        void update( const height_field& field, std::span<const u32> tiles );

        bool empty() const noexcept { return m_levels.empty(); }
        u32 level_count() const noexcept { return static_cast<u32>( m_levels.size() ); }
        u32 nodes_x( u32 level ) const noexcept { return m_levels[ level ].nodes_x; }
        u32 nodes_z( u32 level ) const noexcept { return m_levels[ level ].nodes_z; }
        glm::vec2 height_range( u32 level, u32 x, u32 z ) const noexcept;   // (地面の最小, 地面と描く水面の最大)
        bool has_water( u32 level, u32 x, u32 z ) const noexcept;           // 水の中のサンプルがある
        // 全部のノードの一番高い所(height_range().y)を LOD 0 から順に並べる(LOD の中は x が先)。first_node( level ) は LOD level の最初の番号
        void copy_tops( std::vector<float>& out ) const;
        u32 first_node( u32 level ) const noexcept;
        // ノードを囲む箱(ワールド。x, z は地形の外にはみ出さない)
        void node_bounds( u32 level, u32 x, u32 z, glm::vec3& min, glm::vec3& max ) const noexcept;

        // 描くノードを out に足す(LOD の粗い順とは限らない)
        void select( const lod_query& query, std::vector<lod_node>& out ) const;

    private:
        struct level_data
        {
            u32 nodes_x = 0;
            u32 nodes_z = 0;
            std::vector<glm::vec2> ranges;   // (地面の最小, 地面と描く水面の最大)
            std::vector<u8> wet;             // 水の中のサンプルがある
        };

        struct select_state;
        void select_node( select_state& state, u32 level, u32 x, u32 z ) const;
        void update_parents( u32 level, u32 x, u32 z );

        std::vector<level_data> m_levels;
        glm::vec2 m_origin = { 0.0f, 0.0f };
        glm::vec2 m_size = { 0.0f, 0.0f };   // 地形の大きさ(メートル)
        float m_tile_size = 0.0f;            // LOD 0 のノードの一辺(メートル)
    };
}
