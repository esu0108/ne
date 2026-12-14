#pragma once

// ne::nav の実装だけが読む(Recast / Detour の型)

#include "ne/nav/nav_mesh.h"
#include "ne/nav/nav_query.h"

#include <DetourNavMesh.h>
#include <DetourNavMeshBuilder.h>
#include <DetourNavMeshQuery.h>

#include <array>
#include <memory>

namespace ne::nav
{
    struct detour_mesh_deleter
    {
        void operator()( dtNavMesh* mesh ) const noexcept { dtFreeNavMesh( mesh ); }
    };

    // 多角形の flags(Detour の通る・通らないのマーク)。エリアで絞るので 1 つだけ
    inline constexpr unsigned short walkable_flag = 1;

    struct nav_mesh::impl
    {
        std::unique_ptr<dtNavMesh, detour_mesh_deleter> mesh;
        agent_type agent;
        build_settings settings;
        glm::vec3 origin = glm::vec3( 0.0f );
        u32 max_tiles = 0;
        guid id;
        std::unique_ptr<baked_tiles> baked;           // どちらか一方
        std::unique_ptr<obstacle_tiles> obstacles;
        std::vector<off_mesh_link> links;
    };

    // エリアで通るかを決め、エリアのコストを掛ける(Detour の flags ではエリアの数が足りない。DT_VIRTUAL_QUERYFILTER)
    class area_filter final : public dtQueryFilter
    {
    public:
        explicit area_filter( const query_filter& filter )
        {
            for( u32 a = 0; a < area_count; ++a )
            {
                setAreaCost( static_cast<int>( a ), filter.cost( static_cast<area_id>( a ) ) );
                m_excluded[ a ] = filter.excluded( static_cast<area_id>( a ) ) || a == not_walkable;
            }
            setIncludeFlags( walkable_flag );
        }

        bool passFilter( const dtPolyRef ref, const dtMeshTile* tile, const dtPoly* poly ) const override
        {
            return dtQueryFilter::passFilter( ref, tile, poly ) && poly->getArea() < area_count && !m_excluded[ poly->getArea() ];
        }

    private:
        std::array<bool, area_count> m_excluded{};
    };
}
