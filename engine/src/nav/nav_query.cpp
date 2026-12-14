#include "ne/nav/nav_query.h"

#include "detour_links.h"

#include <DetourCommon.h>

#include <algorithm>
#include <cfloat>

namespace ne::nav
{
    namespace
    {
        const float* f( const glm::vec3& v ) noexcept { return &v.x; }
    }

    // --- query_filter ---

    query_filter::query_filter() noexcept { m_costs.fill( 1.0f ); }

    void query_filter::set_cost( area_id area, float area_cost ) noexcept
    {
        if( area < area_count )
        {
            m_costs[ area ] = std::max( area_cost, 1.0f );
        }
    }

    void query_filter::exclude( area_id area, bool on ) noexcept
    {
        if( area < area_count )
        {
            m_excluded[ area ] = on;
        }
    }

    float query_filter::cost( area_id area ) const noexcept { return area < area_count ? m_costs[ area ] : 1.0f; }
    bool query_filter::excluded( area_id area ) const noexcept { return area >= area_count || m_excluded[ area ]; }

    // --- nav_query ---

    struct nav_query::impl
    {
        struct query_deleter
        {
            void operator()( dtNavMeshQuery* q ) const noexcept { dtFreeNavMeshQuery( q ); }
        };
        std::unique_ptr<dtNavMeshQuery, query_deleter> query;
        query_options options;
        std::vector<dtPolyRef> polygons;
        std::vector<float> straight;
        std::vector<unsigned char> straight_flags;
        std::vector<dtPolyRef> straight_refs;
        const dtNavMesh* mesh = nullptr;

        // 位置を NavMesh の多角形へ寄せる
        std::optional<std::pair<dtPolyRef, glm::vec3>> snap( const glm::vec3& position, const dtQueryFilter& filter ) const
        {
            dtPolyRef ref = 0;
            glm::vec3 nearest( 0.0f );
            if( dtStatusFailed( query->findNearestPoly( f( position ), f( options.search_extent ), &filter, &ref, &nearest.x ) ) || ref == 0 )
            {
                return std::nullopt;
            }
            return std::pair{ ref, nearest };
        }
    };

    nav_query::nav_query( const nav_mesh& mesh, const query_options& options ) : m_impl( std::make_unique<impl>() )
    {
        m_impl->options = options;
        m_impl->query.reset( dtAllocNavMeshQuery() );
        m_impl->query->init( mesh.internals().mesh.get(), static_cast<int>( std::max( options.max_nodes, 16u ) ) );
        m_impl->polygons.resize( std::max( options.max_path_polygons, 2u ) );
        m_impl->straight.resize( m_impl->polygons.size() * 3 );
        m_impl->straight_flags.resize( m_impl->polygons.size() );
        m_impl->straight_refs.resize( m_impl->polygons.size() );
        m_impl->mesh = mesh.internals().mesh.get();
    }

    nav_query::~nav_query() = default;
    nav_query::nav_query( nav_query&& ) noexcept = default;
    nav_query& nav_query::operator=( nav_query&& ) noexcept = default;

    std::optional<glm::vec3> nav_query::nearest_point( const glm::vec3& position, const query_filter& filter )
    {
        const area_filter detour_filter( filter );
        const auto snapped = m_impl->snap( position, detour_filter );
        return snapped ? std::optional<glm::vec3>( snapped->second ) : std::nullopt;
    }

    nav_path nav_query::find_path( const glm::vec3& from, const glm::vec3& to, const query_filter& filter )
    {
        const area_filter detour_filter( filter );
        const auto start = m_impl->snap( from, detour_filter );
        const auto goal = m_impl->snap( to, detour_filter );
        if( !start || !goal )
        {
            return {};
        }
        dtNavMeshQuery& q = *m_impl->query;
        int count = 0;
        const dtStatus status = q.findPath( start->first, goal->first, &start->second.x, &goal->second.x, &detour_filter, m_impl->polygons.data(), &count,
                                            static_cast<int>( m_impl->polygons.size() ) );
        if( dtStatusFailed( status ) || count == 0 )
        {
            return {};
        }
        nav_path path;
        path.complete = m_impl->polygons[ static_cast<std::size_t>( count - 1 ) ] == goal->first && !dtStatusDetail( status, DT_PARTIAL_RESULT );
        glm::vec3 end = goal->second;
        if( !path.complete )   // 届く中で一番近い所(最後の多角形の上)
        {
            q.closestPointOnPoly( m_impl->polygons[ static_cast<std::size_t>( count - 1 ) ], &goal->second.x, &end.x, nullptr );
        }
        int corners = 0;
        const int max_corners = static_cast<int>( m_impl->polygons.size() );
        if( dtStatusFailed( q.findStraightPath( &start->second.x, &end.x, m_impl->polygons.data(), count, m_impl->straight.data(),
                                                m_impl->straight_flags.data(), m_impl->straight_refs.data(), &corners, max_corners ) ) )
        {
            return {};
        }
        path.points.reserve( static_cast<std::size_t>( corners ) );
        for( int i = 0; i < corners; ++i )
        {
            const float* p = &m_impl->straight[ static_cast<std::size_t>( i ) * 3 ];
            path.points.emplace_back( p[ 0 ], p[ 1 ], p[ 2 ] );
            if( ( m_impl->straight_flags[ static_cast<std::size_t>( i ) ] & DT_STRAIGHTPATH_OFFMESH_CONNECTION ) != 0 && i + 1 < corners )
            {
                if( const dtOffMeshConnection* link = m_impl->mesh->getOffMeshConnectionByRef( m_impl->straight_refs[ static_cast<std::size_t>( i ) ] ) )
                {
                    path.links.push_back( { .corner = static_cast<u32>( i ), .kind = kind_of_link( link->userId ) } );
                }
            }
        }
        return path;
    }

    std::optional<raycast_hit> nav_query::raycast( const glm::vec3& from, const glm::vec3& to, const query_filter& filter )
    {
        const area_filter detour_filter( filter );
        const auto start = m_impl->snap( from, detour_filter );
        if( !start )
        {
            return std::nullopt;
        }
        float t = FLT_MAX;
        glm::vec3 normal( 0.0f );
        int count = 0;
        const glm::vec3 end( to.x, start->second.y, to.z );
        if( dtStatusFailed( m_impl->query->raycast( start->first, &start->second.x, &end.x, &detour_filter, &t, &normal.x, m_impl->polygons.data(), &count,
                                                    static_cast<int>( m_impl->polygons.size() ) ) ) )
        {
            return std::nullopt;
        }
        raycast_hit hit;
        hit.hit = t <= 1.0f;
        hit.fraction = hit.hit ? t : 1.0f;
        hit.normal = normal;
        glm::vec3 position = start->second + ( end - start->second ) * hit.fraction;
        if( count > 0 )   // 最後に通った多角形の高さへ
        {
            float height = position.y;
            if( dtStatusSucceed( m_impl->query->getPolyHeight( m_impl->polygons[ static_cast<std::size_t>( count - 1 ) ], &position.x, &height ) ) )
            {
                position.y = height;
            }
        }
        hit.position = position;
        return hit;
    }
}
