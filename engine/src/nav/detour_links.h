#pragma once

// ne::nav の実装だけが読む: off-mesh link を Detour の形に

#include "detour.h"

#include <span>
#include <vector>

namespace ne::nav
{
    // off-mesh link を Detour の形に(dtNavMeshCreateParams::offMeshCon*。userId は種類 | 番号 << 8)
    struct detour_links
    {
        std::vector<float> verts;
        std::vector<float> radii;
        std::vector<unsigned short> flags;
        std::vector<unsigned char> areas;
        std::vector<unsigned char> directions;
        std::vector<unsigned int> ids;

        void assign( std::span<const off_mesh_link> links )
        {
            verts.clear();
            radii.clear();
            flags.clear();
            areas.clear();
            directions.clear();
            ids.clear();
            for( std::size_t i = 0; i < links.size(); ++i )
            {
                const off_mesh_link& l = links[ i ];
                verts.insert( verts.end(), { l.start.x, l.start.y, l.start.z, l.end.x, l.end.y, l.end.z } );
                radii.push_back( l.radius );
                flags.push_back( l.area != not_walkable ? walkable_flag : 0 );
                areas.push_back( l.area );
                directions.push_back( l.bidirectional ? DT_OFFMESH_CON_BIDIR : 0 );
                ids.push_back( static_cast<unsigned int>( l.kind ) | static_cast<unsigned int>( i << 8 ) );
            }
        }

        void fill( dtNavMeshCreateParams& params ) const
        {
            params.offMeshConVerts = verts.data();
            params.offMeshConRad = radii.data();
            params.offMeshConFlags = flags.data();
            params.offMeshConAreas = areas.data();
            params.offMeshConDir = directions.data();
            params.offMeshConUserID = ids.data();
            params.offMeshConCount = static_cast<int>( radii.size() );
        }
    };

    inline link_kind kind_of_link( unsigned int user_id ) noexcept { return static_cast<link_kind>( user_id & 0xff ); }
}
