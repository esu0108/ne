#pragma once

// NavMesh への問い合わせ(Detour の dtNavMeshQuery を包む)。
//
//   nav::nav_query query( mesh );
//   nav::nav_path path = query.find_path( from, to );          // 角を結んだ点の並び(届かなければ近くまで)
//   auto hit = query.raycast( from, to );                      // NavMesh の上をまっすぐ進んで壁に当たるか
//   auto p = query.nearest_point( position );                  // NavMesh の上の一番近い点
//
// - 位置は NavMesh の多角形へ寄せてから使う(search_extent のボックスの中で一番近い多角形。無ければ失敗)
// - query_filter: エリアごとのコスト(距離に掛ける。既定 1)と、通らないエリア
// - 問い合わせは探索の途中の状態を持つので、スレッドごとに 1 つ作る。mesh より先に壊す。mesh のタイルを変えている間は使わない

#include "ne/nav/nav_mesh.h"

#include <array>
#include <memory>
#include <optional>
#include <vector>

namespace ne::nav
{
    class query_filter
    {
    public:
        query_filter() noexcept;
        void set_cost( area_id area, float area_cost ) noexcept;   // エリアのコストを決める(距離に掛ける。1 未満は使わない。探索が最短を保てない)
        void exclude( area_id area, bool on = true ) noexcept;
        float cost( area_id area ) const noexcept;
        bool excluded( area_id area ) const noexcept;

    private:
        std::array<float, area_count> m_costs{};
        std::array<bool, area_count> m_excluded{};
    };

    // 経路の中の off-mesh link(points[ corner ] から points[ corner + 1 ] へ渡る)
    struct path_link
    {
        u32 corner = 0;
        link_kind kind = link_kind::jump;
        friend bool operator==( const path_link&, const path_link& ) = default;
    };

    struct nav_path
    {
        std::vector<glm::vec3> points;   // 始点(寄せた所)から終点(寄せた所)まで。見つからなければ空
        std::vector<path_link> links;    // 経路で渡る off-mesh link(points の順)
        bool complete = false;           // 終点まで届く(false なら、届く中で一番近い所まで)
        bool found() const noexcept { return !points.empty(); }
    };

    struct raycast_hit
    {
        bool hit = false;                       // 壁(NavMesh の端)に当たった
        glm::vec3 position = glm::vec3( 0.0f ); // 当たった所(当たらなければ終点の真上の NavMesh の点)
        glm::vec3 normal = glm::vec3( 0.0f );   // 当たった壁の向き(XZ)
        float fraction = 1.0f;                  // 始点から終点のどこで当たったか(0〜1)
    };

    struct query_options
    {
        glm::vec3 search_extent = glm::vec3( 2.0f, 4.0f, 2.0f );   // 位置を NavMesh に寄せるときに探すボックスの半分の大きさ(m)
        u32 max_nodes = 2048;                                      // 探索で開く多角形の数の上限
        u32 max_path_polygons = 512;
    };

    class nav_query final
    {
    public:
        explicit nav_query( const nav_mesh& mesh, const query_options& options = {} );
        ~nav_query();
        nav_query( nav_query&& ) noexcept;
        nav_query& operator=( nav_query&& ) noexcept;

        std::optional<glm::vec3> nearest_point( const glm::vec3& position, const query_filter& filter = {} );
        nav_path find_path( const glm::vec3& from, const glm::vec3& to, const query_filter& filter = {} );
        std::optional<raycast_hit> raycast( const glm::vec3& from, const glm::vec3& to, const query_filter& filter = {} );   // NavMesh の上で始点から終点へまっすぐ進み、壁に当たるかを調べる(始点が NavMesh に無ければ無し)

    private:
        struct impl;
        std::unique_ptr<impl> m_impl;
    };
}
