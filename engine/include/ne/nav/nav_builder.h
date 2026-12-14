#pragma once

// 三角形から NavMesh を作る(Recast。ボクセルにして歩ける所を求め、領域に分け、多角形にする)。
//
//   nav::build_input input;                            // ワールドの三角形(nav::collect_build_input() がシーンから集める)
//   input.vertices = …; input.indices = …;
//   auto mesh = nav::build_nav_mesh( input, agent, settings, &jobs );
//
// - タイルごとに作る(jobs があれば並列。無ければこのスレッドで順に)。範囲は入力の三角形を囲むボックス
// - 三角形のエリア(areas。空ならすべて ground)のうち、坂が max_slope より急なものは通れない。0 は通れない
// - area_volume: ボックスの中のエリアを替える(0 なら通れなくする)。ボックスは XZ に映した凸包と、Y の範囲で効く
// - links: off-mesh link(nav_mesh::links() にも残す)
// - build_tile(): 1 枚だけ作る(作り直し用)。歩ける所が無ければ空

#include "ne/core/result.h"
#include "ne/nav/nav_mesh.h"
#include "ne/nav/nav_types.h"

#include <vector>

namespace ne::job
{
    class scheduler;
}

namespace ne::nav
{
    struct area_volume
    {
        glm::mat4 world = glm::mat4( 1.0f );   // ボックスのトランスフォーム(中心が原点)
        glm::vec3 half_extents = glm::vec3( 0.5f );
        area_id area = not_walkable;
    };

    struct build_input
    {
        std::vector<glm::vec3> vertices;
        std::vector<u32> indices;          // 三角形の頂点の番号(三角形ごとに 3 つ)
        std::vector<area_id> areas;        // 三角形ごとのエリア(空ならすべて ground)
        std::vector<area_volume> volumes;
        std::vector<off_mesh_link> links;   // 始点のあるタイルに入る(端は radius の中の NavMesh につながる)
    };

    struct build_stats
    {
        u32 tiles = 0;         // 歩ける所のあるタイルの数
        u32 polygons = 0;
        float milliseconds = 0.0f;
    };

    result<nav_mesh> build_nav_mesh( const build_input& input, const agent_type& agent, const build_settings& settings, job::scheduler* jobs = nullptr,
                                     build_stats* stats = nullptr );

    // mesh の原点・エージェント・作り方で 1 枚作る(mesh.baked()->add() に渡す)
    result<std::vector<u8>> build_tile( const build_input& input, const nav_mesh& mesh, tile_coord at );
}
