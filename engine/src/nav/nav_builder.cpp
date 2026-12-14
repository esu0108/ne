#include "ne/nav/nav_builder.h"

#include "ne/job/job.h"

#include "tile_cache.h"

#include <DetourAlloc.h>
#include <DetourNavMeshBuilder.h>
#include <Recast.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <limits>
#include <optional>

namespace ne::nav
{
    namespace
    {
        constexpr int verts_per_polygon = DT_VERTS_PER_POLYGON;   // 6

        struct recast_deleter
        {
            void operator()( rcHeightfield* p ) const noexcept { rcFreeHeightField( p ); }
            void operator()( rcCompactHeightfield* p ) const noexcept { rcFreeCompactHeightfield( p ); }
            void operator()( rcContourSet* p ) const noexcept { rcFreeContourSet( p ); }
            void operator()( rcPolyMesh* p ) const noexcept { rcFreePolyMesh( p ); }
            void operator()( rcPolyMeshDetail* p ) const noexcept { rcFreePolyMeshDetail( p ); }
            void operator()( rcHeightfieldLayerSet* p ) const noexcept { rcFreeHeightfieldLayerSet( p ); }
        };
        template <class T>
        using recast_ptr = std::unique_ptr<T, recast_deleter>;

        struct bounds
        {
            glm::vec3 min = glm::vec3( std::numeric_limits<float>::max() );
            glm::vec3 max = glm::vec3( std::numeric_limits<float>::lowest() );
            bool empty() const noexcept { return min.x > max.x; }
            void add( const glm::vec3& p ) noexcept
            {
                min = glm::min( min, p );
                max = glm::max( max, p );
            }
        };

        bounds input_bounds( const build_input& input )
        {
            bounds b;
            for( const u32 i : input.indices )
            {
                b.add( input.vertices[ i ] );
            }
            return b;
        }

        result<void> check_input( const build_input& input )
        {
            if( input.indices.size() % 3 != 0 )
            {
                return make_error( "NavMesh の入力: インデックスの数が 3 の倍数ではありません" );
            }
            if( !input.areas.empty() && input.areas.size() != input.indices.size() / 3 )
            {
                return make_error( "NavMesh の入力: エリアの数が三角形の数と違います" );
            }
            if( std::ranges::any_of( input.indices, [ & ]( u32 i ) { return i >= input.vertices.size(); } ) )
            {
                return make_error( "NavMesh の入力: インデックスが頂点の外を指しています" );
            }
            if( std::ranges::any_of( input.areas, []( area_id a ) { return a >= area_count; } ) )
            {
                return make_error( std::format( "NavMesh の入力: エリアは 0〜{} です", area_count - 1 ) );
            }
            return {};
        }

        result<void> check_settings( const agent_type& agent, const build_settings& s )
        {
            if( !( s.cell_size > 0.0f ) || !( s.cell_height > 0.0f ) || s.tile_size < 8 )
            {
                return make_error( "NavMesh の作り方: セルの大きさは 0 より大きく、タイルは 8 セル以上にします" );
            }
            if( !( agent.radius >= 0.0f ) || !( agent.height > 0.0f ) || !( agent.max_climb >= 0.0f ) )
            {
                return make_error( "NavMesh のエージェント: 半径・段差は 0 以上、高さは 0 より大きくします" );
            }
            return {};
        }

        // Recast の設定(タイル 1 枚分。Sample_TileMesh と同じ求め方)
        rcConfig tile_config( const agent_type& agent, const build_settings& s )
        {
            rcConfig c{};
            c.cs = s.cell_size;
            c.ch = s.cell_height;
            c.walkableSlopeAngle = agent.max_slope;
            c.walkableHeight = static_cast<int>( std::ceil( agent.height / c.ch ) );
            c.walkableClimb = static_cast<int>( std::floor( agent.max_climb / c.ch ) );
            c.walkableRadius = static_cast<int>( std::ceil( agent.radius / c.cs ) );
            c.maxEdgeLen = static_cast<int>( s.max_edge_length / c.cs );
            c.maxSimplificationError = s.max_simplification;
            c.minRegionArea = static_cast<int>( s.min_region_cells );
            c.mergeRegionArea = static_cast<int>( s.merge_region_cells );
            c.maxVertsPerPoly = verts_per_polygon;
            c.tileSize = static_cast<int>( s.tile_size );
            c.borderSize = c.walkableRadius + 3;   // 隣のタイルとつながるように、外側も少し作る
            c.width = c.tileSize + c.borderSize * 2;
            c.height = c.tileSize + c.borderSize * 2;
            c.detailSampleDist = s.detail_sample_distance < 0.9f ? 0.0f : c.cs * s.detail_sample_distance;
            c.detailSampleMaxError = c.ch * s.detail_max_error;
            return c;
        }

        // XZ の凸包(箱の 8 つの角を映したもの。反時計回り)
        std::vector<glm::vec2> convex_hull( std::vector<glm::vec2> points )
        {
            std::ranges::sort( points, []( const glm::vec2& a, const glm::vec2& b ) { return a.x < b.x || ( a.x == b.x && a.y < b.y ); } );
            const auto cross = []( const glm::vec2& o, const glm::vec2& a, const glm::vec2& b ) { return ( a.x - o.x ) * ( b.y - o.y ) - ( a.y - o.y ) * ( b.x - o.x ); };
            std::vector<glm::vec2> hull( points.size() * 2 );
            std::size_t k = 0;
            for( const glm::vec2& p : points )
            {
                while( k >= 2 && cross( hull[ k - 2 ], hull[ k - 1 ], p ) <= 0.0f )
                {
                    --k;
                }
                hull[ k++ ] = p;
            }
            for( std::size_t i = points.size() - 1, lower = k + 1; i-- > 0; )
            {
                while( k >= lower && cross( hull[ k - 2 ], hull[ k - 1 ], points[ i ] ) <= 0.0f )
                {
                    --k;
                }
                hull[ k++ ] = points[ i ];
            }
            hull.resize( k > 0 ? k - 1 : 0 );
            return hull;
        }

        void mark_volume( rcContext& context, const area_volume& v, rcCompactHeightfield& chf )
        {
            std::vector<glm::vec2> footprint;
            float y_min = std::numeric_limits<float>::max();
            float y_max = std::numeric_limits<float>::lowest();
            for( int i = 0; i < 8; ++i )
            {
                const glm::vec3 corner( ( i & 1 ) ? v.half_extents.x : -v.half_extents.x, ( i & 2 ) ? v.half_extents.y : -v.half_extents.y,
                                        ( i & 4 ) ? v.half_extents.z : -v.half_extents.z );
                const glm::vec3 p = glm::vec3( v.world * glm::vec4( corner, 1.0f ) );
                footprint.emplace_back( p.x, p.z );
                y_min = std::min( y_min, p.y );
                y_max = std::max( y_max, p.y );
            }
            const std::vector<glm::vec2> hull = convex_hull( std::move( footprint ) );
            if( hull.size() < 3 )
            {
                return;
            }
            std::vector<float> verts;
            for( const glm::vec2& p : hull )
            {
                verts.insert( verts.end(), { p.x, y_min, p.y } );
            }
            rcMarkConvexPolyArea( &context, verts.data(), static_cast<int>( hull.size() ), y_min, y_max, v.area, chf );
        }

        // 1 枚分の歩ける所(ボクセルにして、坂・段差・高さで絞り、半径の分を削り、エリアの箱を付けたもの)
        struct tile_field
        {
            rcConfig c{};
            recast_ptr<rcCompactHeightfield> chf;   // 三角形が無ければ空
        };

        // triangles は入力の三角形の番号(タイルの外側を含めて重なるもの)
        result<tile_field> rasterize( rcContext& context, const build_input& input, std::span<const u32> triangles, const agent_type& agent,
                                      const build_settings& settings, const glm::vec3& origin, const bounds& all, tile_coord at )
        {
            tile_field field;
            if( triangles.empty() )
            {
                return field;
            }
            rcConfig& c = field.c;
            c = tile_config( agent, settings );
            const float width = settings.cell_size * static_cast<float>( settings.tile_size );
            c.bmin[ 0 ] = origin.x + static_cast<float>( at.x ) * width - static_cast<float>( c.borderSize ) * c.cs;
            c.bmin[ 1 ] = all.min.y;
            c.bmin[ 2 ] = origin.z + static_cast<float>( at.z ) * width - static_cast<float>( c.borderSize ) * c.cs;
            c.bmax[ 0 ] = origin.x + static_cast<float>( at.x + 1 ) * width + static_cast<float>( c.borderSize ) * c.cs;
            c.bmax[ 1 ] = all.max.y;
            c.bmax[ 2 ] = origin.z + static_cast<float>( at.z + 1 ) * width + static_cast<float>( c.borderSize ) * c.cs;

            recast_ptr<rcHeightfield> solid( rcAllocHeightfield() );
            if( !solid || !rcCreateHeightfield( &context, *solid, c.width, c.height, c.bmin, c.bmax, c.cs, c.ch ) )
            {
                return make_error( "NavMesh: 高さの場を作れません" );
            }
            // 三角形(坂で歩けるかを決め、歩ける所には入力のエリアを付ける)
            std::vector<int> tris;
            tris.reserve( triangles.size() * 3 );
            for( const u32 t : triangles )
            {
                for( u32 k = 0; k < 3; ++k )
                {
                    tris.push_back( static_cast<int>( input.indices[ t * 3 + k ] ) );
                }
            }
            std::vector<unsigned char> areas( triangles.size(), RC_NULL_AREA );
            const float* verts = &input.vertices.front().x;
            const int vertex_count = static_cast<int>( input.vertices.size() );
            rcMarkWalkableTriangles( &context, c.walkableSlopeAngle, verts, vertex_count, tris.data(), static_cast<int>( triangles.size() ), areas.data() );
            for( std::size_t i = 0; i < triangles.size(); ++i )
            {
                if( areas[ i ] == RC_WALKABLE_AREA )
                {
                    areas[ i ] = input.areas.empty() ? ground : input.areas[ triangles[ i ] ];
                }
            }
            if( !rcRasterizeTriangles( &context, verts, vertex_count, tris.data(), areas.data(), static_cast<int>( triangles.size() ), *solid, c.walkableClimb ) )
            {
                return make_error( "NavMesh: 三角形をボクセルにできません" );
            }
            rcFilterLowHangingWalkableObstacles( &context, c.walkableClimb, *solid );
            rcFilterLedgeSpans( &context, c.walkableHeight, c.walkableClimb, *solid );
            rcFilterWalkableLowHeightSpans( &context, c.walkableHeight, *solid );

            recast_ptr<rcCompactHeightfield> chf( rcAllocCompactHeightfield() );
            if( !chf || !rcBuildCompactHeightfield( &context, c.walkableHeight, c.walkableClimb, *solid, *chf ) )
            {
                return make_error( "NavMesh: 歩ける所の場を作れません" );
            }
            solid.reset();
            if( !rcErodeWalkableArea( &context, c.walkableRadius, *chf ) )
            {
                return make_error( "NavMesh: 半径の分を削れません" );
            }
            for( const area_volume& v : input.volumes )
            {
                mark_volume( context, v, *chf );
            }
            field.chf = std::move( chf );
            return field;
        }

        // 1 枚分の Detour のタイル(歩ける所が無ければ空)
        result<std::vector<u8>> build_one( const build_input& input, std::span<const u32> triangles, const agent_type& agent, const build_settings& settings,
                                           const glm::vec3& origin, const bounds& all, tile_coord at, const detour_links& links )
        {
            rcContext context( false );
            auto field = rasterize( context, input, triangles, agent, settings, origin, all, at );
            if( !field )
            {
                return field.error();
            }
            if( !field->chf )
            {
                return std::vector<u8>();
            }
            const rcConfig& c = field->c;
            rcCompactHeightfield* chf = field->chf.get();
            if( !rcBuildDistanceField( &context, *chf ) || !rcBuildRegions( &context, *chf, c.borderSize, c.minRegionArea, c.mergeRegionArea ) )
            {
                return make_error( "NavMesh: 領域に分けられません" );
            }
            recast_ptr<rcContourSet> contours( rcAllocContourSet() );
            if( !contours || !rcBuildContours( &context, *chf, c.maxSimplificationError, c.maxEdgeLen, *contours ) )
            {
                return make_error( "NavMesh: 輪郭を作れません" );
            }
            if( contours->nconts == 0 )
            {
                return std::vector<u8>();
            }
            recast_ptr<rcPolyMesh> polys( rcAllocPolyMesh() );
            if( !polys || !rcBuildPolyMesh( &context, *contours, c.maxVertsPerPoly, *polys ) )
            {
                return make_error( "NavMesh: 多角形を作れません" );
            }
            recast_ptr<rcPolyMeshDetail> detail_mesh( rcAllocPolyMeshDetail() );
            if( !detail_mesh || !rcBuildPolyMeshDetail( &context, *polys, *chf, c.detailSampleDist, c.detailSampleMaxError, *detail_mesh ) )
            {
                return make_error( "NavMesh: 高さの詳細を作れません" );
            }
            if( polys->npolys == 0 )
            {
                return std::vector<u8>();
            }
            if( polys->nverts >= 0xffff )
            {
                return make_error( std::format( "NavMesh: タイル ({}, {}) の頂点が多すぎます。tile_size を小さくしてください", at.x, at.z ) );
            }
            for( int i = 0; i < polys->npolys; ++i )
            {
                polys->flags[ i ] = polys->areas[ i ] != RC_NULL_AREA ? walkable_flag : 0;
            }

            dtNavMeshCreateParams params{};
            params.verts = polys->verts;
            params.vertCount = polys->nverts;
            params.polys = polys->polys;
            params.polyAreas = polys->areas;
            params.polyFlags = polys->flags;
            params.polyCount = polys->npolys;
            params.nvp = polys->nvp;
            params.detailMeshes = detail_mesh->meshes;
            params.detailVerts = detail_mesh->verts;
            params.detailVertsCount = detail_mesh->nverts;
            params.detailTris = detail_mesh->tris;
            params.detailTriCount = detail_mesh->ntris;
            params.walkableHeight = agent.height;
            params.walkableRadius = agent.radius;
            params.walkableClimb = agent.max_climb;
            params.tileX = at.x;
            params.tileY = at.z;
            params.tileLayer = 0;
            rcVcopy( params.bmin, polys->bmin );
            rcVcopy( params.bmax, polys->bmax );
            params.cs = c.cs;
            params.ch = c.ch;
            params.buildBvTree = true;
            links.fill( params );   // Detour が始点のあるタイルのものだけを入れる
            unsigned char* data = nullptr;
            int size = 0;
            if( !dtCreateNavMeshData( &params, &data, &size ) )
            {
                return make_error( std::format( "NavMesh: タイル ({}, {}) のデータを作れません", at.x, at.z ) );
            }
            std::vector<u8> out( data, data + size );
            dtFree( data );
            return out;
        }

        // 1 枚分の中間データ(DetourTileCache の layer。高さの違うレイヤーごとに縮めたもの。歩ける所が無ければ空)
        result<std::vector<std::vector<u8>>> build_layers( const build_input& input, std::span<const u32> triangles, const agent_type& agent,
                                                           const build_settings& settings, const glm::vec3& origin, const bounds& all, tile_coord at )
        {
            rcContext context( false );
            auto field = rasterize( context, input, triangles, agent, settings, origin, all, at );
            if( !field )
            {
                return field.error();
            }
            std::vector<std::vector<u8>> out;
            if( !field->chf )
            {
                return out;
            }
            const rcConfig& c = field->c;
            recast_ptr<rcHeightfieldLayerSet> set( rcAllocHeightfieldLayerSet() );
            if( !set || !rcBuildHeightfieldLayers( &context, *field->chf, c.borderSize, c.walkableHeight, *set ) )
            {
                return make_error( "NavMesh: 中間データのレイヤーに分けられません" );
            }
            fastlz_compressor compressor;
            for( int i = 0; i < set->nlayers; ++i )
            {
                const rcHeightfieldLayer& layer = set->layers[ i ];
                dtTileCacheLayerHeader header{};
                header.magic = DT_TILECACHE_MAGIC;
                header.version = DT_TILECACHE_VERSION;
                header.tx = at.x;
                header.ty = at.z;
                header.tlayer = i;
                rcVcopy( header.bmin, layer.bmin );
                rcVcopy( header.bmax, layer.bmax );
                header.width = static_cast<unsigned char>( layer.width );
                header.height = static_cast<unsigned char>( layer.height );
                header.minx = static_cast<unsigned char>( layer.minx );
                header.maxx = static_cast<unsigned char>( layer.maxx );
                header.miny = static_cast<unsigned char>( layer.miny );
                header.maxy = static_cast<unsigned char>( layer.maxy );
                header.hmin = static_cast<unsigned short>( layer.hmin );
                header.hmax = static_cast<unsigned short>( layer.hmax );
                unsigned char* data = nullptr;
                int size = 0;
                if( dtStatusFailed( dtBuildTileCacheLayer( &compressor, &header, layer.heights, layer.areas, layer.cons, &data, &size ) ) )
                {
                    return make_error( std::format( "NavMesh: タイル ({}, {}) の中間データを作れません", at.x, at.z ) );
                }
                out.emplace_back( data, data + size );
                dtFree( data );
            }
            return out;
        }

        // タイルの範囲(外側の分を含む)に重なる三角形
        bool overlaps( const build_input& input, u32 triangle, float x0, float z0, float x1, float z1 )
        {
            float min_x = std::numeric_limits<float>::max(), min_z = min_x, max_x = std::numeric_limits<float>::lowest(), max_z = max_x;
            for( u32 k = 0; k < 3; ++k )
            {
                const glm::vec3& p = input.vertices[ input.indices[ triangle * 3 + k ] ];
                min_x = std::min( min_x, p.x );
                max_x = std::max( max_x, p.x );
                min_z = std::min( min_z, p.z );
                max_z = std::max( max_z, p.z );
            }
            return max_x >= x0 && min_x <= x1 && max_z >= z0 && min_z <= z1;
        }

        float border_width( const agent_type& agent, const build_settings& s )
        {
            return static_cast<float>( static_cast<int>( std::ceil( agent.radius / s.cell_size ) ) + 3 ) * s.cell_size;
        }
        // シーンを覆うタイルの並び(x が先)
        struct tile_grid
        {
            glm::vec3 origin{ 0.0f };
            float width = 1.0f;   // タイルの幅(m)
            i32 columns = 1;
            i32 rows = 1;

            u32 count() const noexcept { return static_cast<u32>( columns * rows ); }
            tile_coord coord( u32 i ) const noexcept
            {
                return tile_coord{ static_cast<i32>( i % static_cast<u32>( columns ) ), static_cast<i32>( i / static_cast<u32>( columns ) ) };
            }
        };

        tile_grid make_tile_grid( const bounds& all, const build_settings& settings )
        {
            tile_grid grid;
            grid.origin = glm::vec3( all.min.x, 0.0f, all.min.z );
            grid.width = settings.cell_size * static_cast<float>( settings.tile_size );
            grid.columns = std::max( 1, static_cast<i32>( std::ceil( ( all.max.x - all.min.x ) / grid.width ) ) );
            grid.rows = std::max( 1, static_cast<i32>( std::ceil( ( all.max.z - all.min.z ) / grid.width ) ) );
            return grid;
        }

        // 三角形をタイルごとに分ける(外側の border の分も含めて、重なるタイルすべてへ)
        std::vector<std::vector<u32>> split_triangles( const build_input& input, const tile_grid& grid, float border )
        {
            std::vector<std::vector<u32>> buckets( grid.count() );
            const auto cell = [ & ]( float v, float o, i32 count ) { return std::clamp( static_cast<i32>( std::floor( ( v - o ) / grid.width ) ), 0, count - 1 ); };
            for( u32 t = 0; t < input.indices.size() / 3; ++t )
            {
                bounds b;
                for( u32 k = 0; k < 3; ++k )
                {
                    b.add( input.vertices[ input.indices[ t * 3 + k ] ] );
                }
                const i32 x0 = cell( b.min.x - border, grid.origin.x, grid.columns ), x1 = cell( b.max.x + border, grid.origin.x, grid.columns );
                const i32 z0 = cell( b.min.z - border, grid.origin.z, grid.rows ), z1 = cell( b.max.z + border, grid.origin.z, grid.rows );
                for( i32 z = z0; z <= z1; ++z )
                {
                    for( i32 x = x0; x <= x1; ++x )
                    {
                        buckets[ static_cast<std::size_t>( z * grid.columns + x ) ].push_back( t );
                    }
                }
            }
            return buckets;
        }

        // タイルごとに build( 番号, 座標 ) を呼ぶ(jobs があれば並列)
        template<typename Build>
        void for_each_tile( const tile_grid& grid, job::scheduler* jobs, Build&& build )
        {
            const auto build_range = [ & ]( u32 begin, u32 end ) {
                for( u32 i = begin; i < end; ++i )
                {
                    build( i, grid.coord( i ) );
                }
            };
            if( jobs != nullptr && grid.count() > 1 )
            {
                jobs->parallel_for( grid.count(), 1, [ & ]( job::range r, u32 ) { build_range( r.begin, r.end ); } );
            }
            else
            {
                build_range( 0, grid.count() );
            }
        }

        // タイルを作るのに要るもの
        struct tile_sources
        {
            const build_input& input;
            const agent_type& agent;
            const build_settings& settings;
            const bounds& all;
            const tile_grid& grid;
            const std::vector<std::vector<u32>>& buckets;
            job::scheduler* jobs;

            nav_mesh_desc desc( u32 max_tiles ) const
            {
                return nav_mesh_desc{ .agent = agent, .settings = settings, .origin = grid.origin, .max_tiles = std::max( max_tiles, 1u ) };
            }
        };

        // 焼いたタイルの NavMesh(タイルを並列に作り、このスレッドで順に足す)
        result<nav_mesh> build_baked_mesh( const tile_sources& from )
        {
            auto created = nav_mesh::create( from.desc( from.grid.count() ) );
            if( !created )
            {
                return created.error();
            }
            nav_mesh mesh = std::move( created ).value();
            detour_links links;
            links.assign( from.input.links );
            std::vector<result<std::vector<u8>>> built( from.grid.count(), std::vector<u8>() );
            for_each_tile( from.grid, from.jobs, [ & ]( u32 i, tile_coord at ) {
                built[ i ] = build_one( from.input, from.buckets[ i ], from.agent, from.settings, from.grid.origin, from.all, at, links );
            } );
            for( u32 i = 0; i < from.grid.count(); ++i )
            {
                if( !built[ i ] )
                {
                    return built[ i ].error();
                }
                if( built[ i ]->empty() )
                {
                    continue;
                }
                if( auto added = mesh.baked()->add( from.grid.coord( i ), *built[ i ] ); !added )
                {
                    return added.error();
                }
            }
            mesh.set_links( from.input.links );
            return mesh;
        }

        // 動く障害物の NavMesh(中間データを並列に作り、レイヤーの数で NavMesh を作ってタイルを作る)
        result<nav_mesh> build_obstacle_mesh( const tile_sources& from )
        {
            std::vector<result<std::vector<std::vector<u8>>>> built( from.grid.count(), std::vector<std::vector<u8>>() );
            for_each_tile( from.grid, from.jobs, [ & ]( u32 i, tile_coord at ) {
                built[ i ] = build_layers( from.input, from.buckets[ i ], from.agent, from.settings, from.grid.origin, from.all, at );
            } );
            std::vector<tile_layer> layers;
            for( u32 i = 0; i < from.grid.count(); ++i )
            {
                if( !built[ i ] )
                {
                    return built[ i ].error();
                }
                for( u32 l = 0; l < built[ i ]->size(); ++l )
                {
                    layers.push_back( { .at = from.grid.coord( i ), .layer = l, .data = ( *built[ i ] )[ l ] } );
                }
            }
            return nav_mesh::from_layers( from.desc( static_cast<u32>( layers.size() ) ), layers, from.input.links );
        }
    }

    result<nav_mesh> build_nav_mesh( const build_input& input, const agent_type& agent, const build_settings& settings, job::scheduler* jobs, build_stats* stats )
    {
        const auto started = std::chrono::steady_clock::now();
        if( auto checked = check_input( input ); !checked )
        {
            return checked.error();
        }
        if( auto checked = check_settings( agent, settings ); !checked )
        {
            return checked.error();
        }
        if( input.indices.empty() )
        {
            return make_error( "NavMesh の入力: 三角形がありません(静的なコライダーが無い)" );
        }
        const bounds all = input_bounds( input );
        const tile_grid grid = make_tile_grid( all, settings );
        const std::vector<std::vector<u32>> buckets = split_triangles( input, grid, border_width( agent, settings ) );
        const tile_sources from{ .input = input, .agent = agent, .settings = settings, .all = all, .grid = grid, .buckets = buckets, .jobs = jobs };
        result<nav_mesh> mesh = settings.dynamic_obstacles ? build_obstacle_mesh( from ) : build_baked_mesh( from );
        if( mesh && stats != nullptr )
        {
            *stats = build_stats{ .tiles = static_cast<u32>( mesh->tiles().size() ),
                                  .polygons = mesh->polygon_count(),
                                  .milliseconds = std::chrono::duration<float, std::milli>( std::chrono::steady_clock::now() - started ).count() };
        }
        return mesh;
    }

    result<std::vector<u8>> build_tile( const build_input& input, const nav_mesh& mesh, tile_coord at )
    {
        if( mesh.obstacles() != nullptr )
        {
            return make_error( "動く障害物の NavMesh はタイルを 1 枚ずつ作り直せません(焼き直してください)" );
        }
        if( auto checked = check_input( input ); !checked )
        {
            return checked.error();
        }
        if( input.indices.empty() )
        {
            return std::vector<u8>();
        }
        const float width = mesh.tile_width();
        const float border = border_width( mesh.agent(), mesh.settings() );
        const float x0 = mesh.origin().x + static_cast<float>( at.x ) * width - border;
        const float z0 = mesh.origin().z + static_cast<float>( at.z ) * width - border;
        std::vector<u32> triangles;
        for( u32 t = 0; t < input.indices.size() / 3; ++t )
        {
            if( overlaps( input, t, x0, z0, x0 + width + border * 2.0f, z0 + width + border * 2.0f ) )
            {
                triangles.push_back( t );
            }
        }
        detour_links links;
        links.assign( input.links );
        return build_one( input, triangles, mesh.agent(), mesh.settings(), mesh.origin(), input_bounds( input ), at, links );
    }
}
