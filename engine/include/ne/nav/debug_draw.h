#pragma once

// NavMesh と経路とエージェントをデバッグ描画の線で描く(scene::debug_draw)。
// 多角形の輪郭をエリアの色で、少し浮かせて描く(地面に埋もれないように)。
// エージェント: 半径の輪(状態の色: 動いている緑、着いた水色、待っている・止まっている灰、届かない橙)、残りの経路、速度の矢印。
// 障害物: ボックス・円柱の輪郭

#include "ne/nav/nav_mesh.h"
#include "ne/nav/nav_query.h"
#include "ne/scene/debug_draw.h"

#include <entt/entity/fwd.hpp>

#include <span>

namespace ne::nav
{
    struct nav_draw_options
    {
        float lift = 0.05f;        // 線を NavMesh から浮かせる高さ(メートル。地面に埋もれないように)
        bool depth_test = true;
        float width = 1.5f;
    };

    glm::vec4 area_color( area_id area ) noexcept;   // エリアの線の色(ground は水色、ほかは番号から決めた色)
    void draw_nav_mesh( const nav_mesh& mesh, scene::debug_draw& debug, const nav_draw_options& options = {} );
    void draw_nav_path( const nav_path& path, scene::debug_draw& debug, const glm::vec4& color = scene::debug_color::yellow, float lift = 0.1f );
    void draw_nav_agents( const entt::registry& registry, float radius, scene::debug_draw& debug );
    void draw_nav_obstacles( const entt::registry& registry, scene::debug_draw& debug );   // nav_obstacle の形を線で描く(橙)
    // off-mesh link(跳ぶものは弧、ほかは線。端に半径の輪、向きの矢印。片方向なら終点だけ)
    void draw_nav_links( std::span<const off_mesh_link> links, scene::debug_draw& debug, const glm::vec4& color = glm::vec4( 0.9f, 0.4f, 1.0f, 1.0f ) );
}
